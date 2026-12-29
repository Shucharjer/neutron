#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>
#include <neutron/ecs.hpp>
#include <neutron/execution.hpp>
#include <neutron/print.hpp>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <conio.h>
    #include <io.h>
    #include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
    #include <poll.h>
    #include <termios.h>
    #include <unistd.h>
#endif

using namespace neutron;

namespace {

using enum stage;

constexpr int tick_hz          = 20;
constexpr int enemy_step_ticks = 8; // 0.4s per guard step at 20 Hz
constexpr int map_width        = 15;
constexpr int map_height       = 9;
constexpr int spawn_x          = 1;
constexpr int spawn_y          = 1;

constexpr std::array<std::string_view, map_height> board_layout{
    "###############", // 0
    "#             #", // 1
    "# ###  #  ##  #", // 2
    "#   #     #   #", // 3
    "#   #  #  #   #", // 4
    "#      #      #", // 5
    "# ###  #  ### #", // 6
    "#      #      #", // 7
    "###############", // 8
};

enum class key_event : std::uint8_t {
    none,
    eof,
    quit,
    up,
    down,
    left,
    right,
    unknown,
};

key_event decode_ascii(unsigned char ch) noexcept {
    if (ch == '\x03' || ch == '\x04') {
        return key_event::quit;
    }
    switch (std::tolower(ch)) {
    case 'w':
        return key_event::up;
    case 's':
        return key_event::down;
    case 'a':
        return key_event::left;
    case 'd':
        return key_event::right;
    case 'q':
        return key_event::quit;
    default:
        return key_event::unknown;
    }
}

/// @brief RAII guard for raw non-blocking input and alternate screen buffer.
class terminal_session {
public:
    terminal_session() noexcept { enter(); }

    terminal_session(const terminal_session&)            = delete;
    terminal_session& operator=(const terminal_session&) = delete;
    terminal_session(terminal_session&&)                 = delete;
    terminal_session& operator=(terminal_session&&)      = delete;

    ~terminal_session() noexcept { leave(); }

    [[nodiscard]] bool interactive_input() const noexcept { return in_tty_; }
    [[nodiscard]] bool interactive_output() const noexcept { return out_tty_; }

    /// @brief Polls at most one key event without blocking the tick loop.
    [[nodiscard]] key_event poll_key() const noexcept {
#if defined(_WIN32)
        if (!in_tty_) {
            char ch = '\0';
            while (std::cin.get(ch)) {
                const auto uch = static_cast<unsigned char>(ch);
                if (!std::isspace(uch)) {
                    return decode_ascii(uch);
                }
            }
            return key_event::eof;
        }
        if (_kbhit() == 0) {
            return key_event::none;
        }
        return read_windows_key();
#elif defined(__unix__) || defined(__APPLE__)
        pollfd pfd{ .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
        for (;;) {
            const int ready = ::poll(&pfd, 1, 0);
            if (ready <= 0) {
                return (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0
                           ? key_event::eof
                           : key_event::none;
            }
            unsigned char ch = 0;
            const auto n     = ::read(STDIN_FILENO, &ch, 1);
            if (n <= 0) {
                return key_event::eof;
            }
            if (!in_tty_ && std::isspace(ch)) {
                continue;
            }
            if (in_tty_ && ch == '\x1b') {
                return read_escape_sequence();
            }
            return decode_ascii(ch);
        }
#else
        char ch = '\0';
        while (std::cin.get(ch)) {
            const auto uch = static_cast<unsigned char>(ch);
            if (!std::isspace(uch)) {
                return decode_ascii(uch);
            }
        }
        return key_event::eof;
#endif
    }

    /// @brief Blocks for one keypress before leaving the alternate screen.
    void wait_any_key() const noexcept {
        if (!in_tty_) {
            return;
        }
#if defined(_WIN32)
        static_cast<void>(_getch());
#elif defined(__unix__) || defined(__APPLE__)
        pollfd pfd{ .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
        if (::poll(&pfd, 1, -1) > 0 && (pfd.revents & POLLIN) != 0) {
            unsigned char ch = 0;
            static_cast<void>(::read(STDIN_FILENO, &ch, 1));
        }
#endif
    }

    void leave() noexcept {
        if (!active_) {
            return;
        }
        active_ = false;

        if (out_tty_) {
            std::cout << "\x1b[?25h\x1b[?1049l";
            std::cout.flush();
        }

#ifdef _WIN32
        if (out_mode_saved_) {
            SetConsoleMode(stdout_handle_, saved_out_mode_);
            out_mode_saved_ = false;
        }
#elif defined(__unix__) || defined(__APPLE__)
        if (termios_saved_) {
            ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_termios_);
            termios_saved_ = false;
        }
#endif
    }

private:
#ifdef _WIN32
    static key_event read_windows_key() noexcept {
        const int raw = _getch();
        if (raw == 0 || raw == 0xE0) {
            switch (_getch()) {
            case 72:
                return key_event::up;
            case 80:
                return key_event::down;
            case 75:
                return key_event::left;
            case 77:
                return key_event::right;
            default:
                return key_event::unknown;
            }
        }
        return decode_ascii(static_cast<unsigned char>(raw));
    }
#elif defined(__unix__) || defined(__APPLE__)
    static key_event read_escape_sequence() noexcept {
        pollfd pfd{ .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
        unsigned char seq0 = 0;
        unsigned char seq1 = 0;
        if (::poll(&pfd, 1, 5) > 0 && ::read(STDIN_FILENO, &seq0, 1) == 1 &&
            seq0 == '[' && ::poll(&pfd, 1, 5) > 0 &&
            ::read(STDIN_FILENO, &seq1, 1) == 1) {
            switch (seq1) {
            case 'A':
                return key_event::up;
            case 'B':
                return key_event::down;
            case 'C':
                return key_event::right;
            case 'D':
                return key_event::left;
            default:
                return key_event::unknown;
            }
        }
        return key_event::none;
    }
#endif

    void enter() noexcept {
#ifdef _WIN32
        in_tty_        = _isatty(_fileno(stdin)) != 0;
        out_tty_       = _isatty(_fileno(stdout)) != 0;
        stdout_handle_ = GetStdHandle(STD_OUTPUT_HANDLE);
        if (out_tty_ && stdout_handle_ != INVALID_HANDLE_VALUE &&
            GetConsoleMode(stdout_handle_, &saved_out_mode_) != 0) {
            out_mode_saved_ = true;
            SetConsoleMode(
                stdout_handle_,
                saved_out_mode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
#elif defined(__unix__) || defined(__APPLE__)
        in_tty_  = ::isatty(STDIN_FILENO) != 0;
        out_tty_ = ::isatty(STDOUT_FILENO) != 0;
        if (in_tty_ && ::tcgetattr(STDIN_FILENO, &saved_termios_) == 0) {
            termios raw = saved_termios_;
            raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG);
            raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
            raw.c_cc[VMIN]  = 0;
            raw.c_cc[VTIME] = 0;
            if (::tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0) {
                termios_saved_ = true;
            }
        }
#endif
        if (out_tty_) {
            std::cout << "\x1b[?1049h\x1b[?25l\x1b[H\x1b[J";
            std::cout.flush();
        }
        active_ = true;
    }

    bool active_{};
    bool in_tty_{};
    bool out_tty_{};
#ifdef _WIN32
    HANDLE stdout_handle_{ INVALID_HANDLE_VALUE };
    DWORD saved_out_mode_{};
    bool out_mode_saved_{};
#elif defined(__unix__) || defined(__APPLE__)
    termios saved_termios_{};
    bool termios_saved_{};
#endif
};

struct position {
    using component_concept = component_tag;
    int x{};
    int y{};
};

struct prev_position {
    using component_concept = component_tag;
    int x{};
    int y{};
};

struct velocity {
    using component_concept = component_tag;
    int dx{};
    int dy{};
};

struct player_tag {
    using component_concept = component_tag;
};

struct coin_tag {
    using component_concept = component_tag;
};

struct enemy_tag {
    using component_concept = component_tag;
};

struct game_state {
    using resource_concept = resource_tag;
    int hp{ 3 };
    int score{};
    int target_score{ 5 };
    std::uint64_t ticks{};
    int enemy_cooldown{ enemy_step_ticks };
    bool won{};
    bool lost{};
    std::string status{ "Collect all 5 coins ($) and avoid guards (E)." };
};

/// @brief Shared control state bridging `console_application` and ECS systems.
struct game_control {
    key_event pending_key{ key_event::none };
    bool finished{};
    bool running{ true };
    bool alt_screen{};
};

bool is_wall(int x, int y) noexcept {
    if (x < 0 || x >= map_width || y < 0 || y >= map_height) {
        return true;
    }
    return board_layout[static_cast<std::size_t>(y)]
                       [static_cast<std::size_t>(x)] == '#';
}

void spawn_world(commands cmds) {
    cmds.spawn(
        player_tag{}, position{ .x = spawn_x, .y = spawn_y },
        prev_position{ .x = spawn_x, .y = spawn_y });

    constexpr std::array<position, 5> coins{
        position{  .x = 4, .y = 1 },
        position{  .x = 1, .y = 7 },
        position{  .x = 9, .y = 3 },
        position{ .x = 12, .y = 2 },
        position{ .x = 12, .y = 7 },
    };
    for (const auto& pos : coins) {
        cmds.spawn(coin_tag{}, pos);
    }

    cmds.spawn(
        enemy_tag{}, position{ .x = 5, .y = 4 },
        prev_position{ .x = 5, .y = 4 }, velocity{ .dx = 0, .dy = -1 });
    cmds.spawn(
        enemy_tag{}, position{ .x = 11, .y = 5 },
        prev_position{ .x = 11, .y = 5 }, velocity{ .dx = 1, .dy = 0 });
}

void apply_player_input(
    query<with<position&, prev_position&, player_tag>> players,
    res<game_state&> state, global<game_control&> control) {
    auto& [game] = state;
    auto& [ctrl] = control;

    const key_event key = ctrl.pending_key;
    ctrl.pending_key    = key_event::none;
    if (game.won || game.lost) {
        return;
    }

    ++game.ticks;

    // Record previous position every tick so stationary swap collisions work.
    for (auto [pos, prev] : players.get()) {
        prev = { .x = pos.x, .y = pos.y };
    }

    int dx = 0;
    int dy = 0;
    switch (key) {
    case key_event::none:
        return;
    case key_event::up:
        dy = -1;
        break;
    case key_event::down:
        dy = 1;
        break;
    case key_event::left:
        dx = -1;
        break;
    case key_event::right:
        dx = 1;
        break;
    case key_event::unknown:
        game.status = "Use WASD / Arrows to move, q to quit.";
        return;
    case key_event::eof:
    case key_event::quit:
        return;
    }

    for (auto [pos, prev] : players.get()) {
        const int next_x = pos.x + dx;
        const int next_y = pos.y + dy;
        if (is_wall(next_x, next_y)) {
            game.status = "Blocked by a wall.";
            return;
        }
        pos.x = next_x;
        pos.y = next_y;
        game.status.clear();
    }
}

void move_enemies(
    query<with<position&, prev_position&, velocity&, enemy_tag>> enemies,
    res<game_state&> state) {
    auto& [game] = state;
    if (game.won || game.lost) {
        return;
    }

    for (auto [pos, prev, vel] : enemies.get()) {
        prev = { .x = pos.x, .y = pos.y };
    }

    if (--game.enemy_cooldown > 0) {
        return;
    }
    game.enemy_cooldown = enemy_step_ticks;

    for (auto [pos, prev, vel] : enemies.get()) {
        int next_x = pos.x + vel.dx;
        int next_y = pos.y + vel.dy;
        if (is_wall(next_x, next_y)) {
            vel.dx = -vel.dx;
            vel.dy = -vel.dy;
            next_x = pos.x + vel.dx;
            next_y = pos.y + vel.dy;
        }
        if (!is_wall(next_x, next_y)) {
            pos.x = next_x;
            pos.y = next_y;
        }
    }
}

void resolve_interactions(
    commands cmds, query<with<position&, prev_position&, player_tag>> players,
    query<with<const position&, coin_tag>> coins,
    query<with<const position&, const prev_position&, enemy_tag>> enemies,
    res<game_state&> state) {
    auto& [game] = state;
    if (game.won || game.lost) {
        return;
    }

    position player_pos{};
    prev_position player_prev{};
    bool has_player = false;
    for (auto [pos, prev] : players.get()) {
        player_pos  = pos;
        player_prev = prev;
        has_player  = true;
    }
    if (!has_player) {
        return;
    }

    std::vector<entity_t> collected;
    for (auto [entity, coin_pos] : coins.get_with_entity()) {
        if (coin_pos.x == player_pos.x && coin_pos.y == player_pos.y) {
            collected.push_back(entity);
        }
    }
    for (entity_t entity : collected) {
        cmds.kill(entity);
        ++game.score;
        game.status = "Picked up a coin!";
    }

    if (game.score >= game.target_score) {
        game.won    = true;
        game.status = "All coins collected! You win!";
        return;
    }

    for (auto [enemy_pos, enemy_prev] : enemies.get()) {
        const bool same_cell =
            enemy_pos.x == player_pos.x && enemy_pos.y == player_pos.y;
        const bool swapped =
            enemy_pos.x == player_prev.x && enemy_pos.y == player_prev.y &&
            enemy_prev.x == player_pos.x && enemy_prev.y == player_pos.y;
        if (same_cell || swapped) {
            --game.hp;
            if (game.hp <= 0) {
                game.lost   = true;
                game.status = "Caught by a guard! Game over.";
            } else {
                for (auto [pos, prev] : players.get()) {
                    pos.x = spawn_x;
                    pos.y = spawn_y;
                    prev  = { .x = spawn_x, .y = spawn_y };
                }
                game.status = "Hit by a guard! Returned to spawn.";
            }
            return;
        }
    }
}

void render_board(
    query<with<const position&, player_tag>> players,
    query<with<const position&, coin_tag>> coins,
    query<with<const position&, enemy_tag>> enemies,
    res<const game_state> state, global<game_control&> control) {
    const auto& [game] = state;
    auto& [ctrl]       = control;

    std::array<std::string, map_height> frame;
    for (std::size_t y = 0; y < map_height; ++y) {
        frame[y] = std::string(board_layout[y]);
    }
    for (auto [pos] : coins.get()) {
        frame[static_cast<std::size_t>(pos.y)]
             [static_cast<std::size_t>(pos.x)] = '$';
    }
    for (auto [pos] : enemies.get()) {
        frame[static_cast<std::size_t>(pos.y)]
             [static_cast<std::size_t>(pos.x)] = 'E';
    }
    for (auto [pos] : players.get()) {
        frame[static_cast<std::size_t>(pos.y)]
             [static_cast<std::size_t>(pos.x)] = '@';
    }

    const std::string_view eol = ctrl.alt_screen ? "\x1b[K" : "";
    if (ctrl.alt_screen) {
        std::cout << "\x1b[H";
    }
    println("=== Neutron ECS Coin Collector ({} Hz) ==={}", tick_hz, eol);
    println(
        "HP: {} | Score: {}/{} | Tick: {}{}", game.hp, game.score,
        game.target_score, game.ticks, eol);
    for (const auto& row : frame) {
        println("{}{}", row, eol);
    }
    println("{}{}", game.status, eol);
    if (game.won || game.lost) {
        ctrl.finished = true;
        ctrl.running  = false;
    } else {
        println("Controls: WASD / Arrows move | q quit{}", eol);
    }
    if (ctrl.alt_screen) {
        std::cout << "\x1b[J";
    } else {
        println("");
    }
    std::cout.flush();
}

class console_application {
public:
    bool poll_events() {
        auto [ctrl]         = global<game_control&>{};
        const key_event key = terminal_->poll_key();
        if (key == key_event::eof || key == key_event::quit) {
            ctrl.running = false;
            return true;
        }
        ctrl.pending_key = key;
        return false;
    }

    bool is_running() {
        auto [ctrl] = global<const game_control>{};
        return ctrl.running;
    }

    void render_begin() {}

    void render_end() {
        auto [ctrl] = global<const game_control>{};
        if (ctrl.finished && terminal_->interactive_input() &&
            terminal_->interactive_output()) {
            print("Press any key to exit...");
            std::cout.flush();
            terminal_->wait_any_key();
        }
    }

    template <auto World>
    int run() {
        terminal_session session;
        terminal_ = &session;

        auto [ctrl] = global<game_control&>{};
        ctrl = game_control{ .alt_screen = session.interactive_output() };

        execution::inline_scheduler scheduler;
        auto rt        = make_runtime<World>(scheduler, this);
        const int code = rt.run();

        terminal_ = nullptr;
        session.leave();
        println("See yaa!");
        return code;
    }

private:
    terminal_session* terminal_{};
};

} // namespace

int main() {
    constexpr auto world =
        world_desc | execute<tick_rate<tick_hz>> | enable_events |
        enable_render | add_systems<startup, &spawn_world> |
        add_systems<
            update, &apply_player_input,
            { &move_enemies, after<&apply_player_input> },
            { &resolve_interactions, after<&move_enemies> }> |
        add_systems<render, &render_board>;
    return console_application{} | run_worlds<world>();
}
