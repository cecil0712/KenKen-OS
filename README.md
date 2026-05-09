# KenKen OS: Terminal-Based Multiplayer Puzzle Experience

<p align="center">
  <img src="https://img.shields.io/badge/Language-C-blue.svg" alt="C Language">
  <img src="https://img.shields.io/badge/UI-ncurses-green.svg" alt="ncurses">
  <img src="https://img.shields.io/badge/Platform-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey.svg" alt="Platform">
</p>

**KenKen OS** is a highly advanced, terminal-based KenKen puzzle game written entirely in C. It goes far beyond a simple Sudoku/KenKen clone by introducing real-time LAN multiplayer, procedural puzzle generation, a tactical "Fog of War" mode, an endless survival mode, and a fully-featured global leaderboard system.

---

## Table of Contents
1. [Features](#comprehensive-feature-list)
2. [Screenshots & Demo](#screenshots--demo)
3. [Installation & Build](#installation--build)
4. [Controls](#controls)
5. [Implementation Details](#implementation-details)
6. [Project Structure](#project-structure)

---

## Comprehensive Feature List

### Diverse Solo Game Modes
* **Procedural Standard Mode:** Play generated grids ranging from `3x3` up to `9x9` across 3 difficulty tiers (Easy, Normal, Hard).
* **Tactical "Fog of War":** A hardcore mode where visibility is restricted to a small radius around your cursor. Memorization is key!
* **Endless Survival:** A race against time. Solve matrices as fast as possible to earn bonus time. Grid sizes automatically scale up as you progress through stages.
* **Daily Challenge:** A daily seeded, 3-stage progressive gauntlet. Hints are strictly disabled, and your time/clears are uploaded to the Daily Global Leaderboard.
* **Custom Random & Slot Machine:** Let the system randomly roll a combination of grid size, difficulty, and game mode (Standard, Fog, or Endless) for a surprise challenge.
* **Holo-Deck Tutorial:** A step-by-step interactive simulation with visual flashing indicators to teach new players the rules of KenKen.

### Advanced Real-Time Multiplayer
* **Zero-Config LAN Matchmaking:** The client uses UDP broadcasting to automatically scan and connect to the local server. No IP configuration required!
* **Server Room Lobby:** Browse active rooms, view host names, game modes, and player counts, or create your own custom room.
* **Co-op Relay (2-4 Players):** Team up to solve a massive grid. The board is divided into dynamically assigned "Color Zones." You can *only* input numbers into your assigned cages, requiring intense teamwork and communication.
* **1v1 Versus Duel:** Real-time split-screen racing. Watch your opponent's progress bar fill up as you both tackle the exact same puzzle seed.
* **Combo System & "Ink Attack":** Fast, consecutive correct answers build a Combo. Reaching a 5x Combo in 1V1 mode launches an "Ink Attack," temporarily blinding your opponent's cells with red glitches!
* **Live Danmaku & Emotes:** Press `E` to open the emote wheel and send floating text reactions (Cry, Angry, Smile) flying across your opponent's screen in real-time.

### In-Game Mechanics & Utility Tools
* **Smart Draft Mode (Pencil Marks):** Press `M` to toggle Draft Mode, allowing you to input multiple small "candidate" numbers inside a single cell (implemented via bitmask logic).
* **Undo System:** Made a mistake? A stack-based memory allows you to undo your moves up to 1,000 steps back.
* **Dynamic Hint System:** Sacrifices a limited hint token to instantly reveal and lock the correct number for a random empty cell.
* **Save & Resume:** Mid-game interruptions? Save your exact session state (including draft marks and elapsed time) to an encrypted local `.dat` file and resume later.

### Progression, Profiles & Leaderboards
* **Multi-User Profiles:** Create, select, and delete local user profiles. The game tracks individual stats for each player.
* **Comprehensive Stat Tracking:** View your dedicated "Trophy Vault" to see win counts for every single mode, plus your Top 5 fastest times categorized by grid size and rule set.
* **Global Leaderboards:** A fully-featured ranking system. Filter global records by Mode (Standard, Endless, Daily, Co-op, 1v1), Grid Size, and Difficulty. 
* **Cloud Sync:** Your local records automatically synchronize with the server's master ladder whenever you connect to the network.

### System, UI/UX & Server Architecture
* **Animated Terminal UI:** Built completely in `ncurses`, featuring matrix-style "decrypting" board reveals, countdown animations, and glitch transitions.
* **Built-in Audio Player:** Integrated music system supporting BGM tracks and victory fanfares.
* **Customizable Themes:** Switch between the classic "Arcade Roster" menu or the sci-fi "Tactical HUD" menu style.
* **Dedicated Server Dashboard:** The server runs its own TUI, providing the admin with live uptime metrics, active room statuses, connected hostnames, and scrollable real-time event logs.

---

## Screenshots & Demo

<p align="center">
  <img src="./img/main_menu1.gif" width="49%" alt="Main Menu Theme_1">
  &nbsp;
  <img src="./img/main_menu2.gif" width="48%" alt="Main Menu Theme_2">
</p>
<p align="center">
  <em>Left: Tactical HUD Main Menu Theme_1 | Right: Theme_2</em>
</p>
<p align="center">
  <img src="./img/game_play.gif" width="100%" alt="Gameplay Mode">
</p>
<p align="center">
  <em>Standard Gameplay</em>
</p>

<br>

<p align="center">
  <img src="./img/multiplayer.gif" width="48%" alt="1v1 Multiplayer Duel with Danmaku">
  &nbsp;
  <img src="./img/server_dashboard.gif" width="47%" alt="Server TUI Dashboard">
</p>
<p align="center">
  <em>Left: Intense 1v1 Split-Screen Duel with Live Danmaku Emotes | Right: Dedicated Server Admin Dashboard</em>
</p>

---

## Installation & Build

### Prerequisites
* CMake
* Make
* GCC Compiler
* `ncurses` library (Linux/macOS)

### Compiling the Project

1. Clone the repository:
   ```bash
   git clone https://github.com/cecil0712/KenKen-OS.git
   cd KenKen-OS
   ```

2. Create a build directory and run CMake:
   ```bash
   mkdir build
   cd build
   cmake ..
   make
   ```

3. Return to the root directory (Crucial for Audio/BGM to work!):
   ```bash
   cd ..
   ```

### Running the Game
To play multiplayer, start the server on one machine first:
```bash
./build/kenken_server
```
Then, open a new terminal window and start the client:
```bash
./build/kenken_client
```

---

## Controls

* **`W` `A` `S` `D` / `Arrow Keys`**: Move Cursor
* **`1` - `9`**: Input Number
* **`0` / `Space` / `Backspace`**: Erase Number
* **`M`**: Toggle Draft (Pencil) Mode
* **`U`**: Undo Last Move
* **`C`**: Clear Board
* **`H`**: Use Hint
* **`E`**: Open Emote Menu (Multiplayer)
* **`Q`**: Quit / Surrender

---

## Implementation Details

This project is built with a robust architecture separating logic, UI, networking, and storage.

### 1. Procedural Generation Algorithm (`kenken_logic.c`)
Puzzles are not hardcoded. The generation works in three phases:
1. **Latin Square Generation:** A backtracking algorithm fills the `NxN` grid so no row or column contains duplicate numbers.
2. **Cage Partitioning:** A Random Walk algorithm groups adjacent cells into "cages" of sizes ranging from 1 to 4 cells.
3. **Operator Assignment:** Based on the values inside a cage, the system calculates and assigns valid mathematical operators (`+`, `-`, `*`, `/`).

### 2. Networking Engine (`kenken_network.c` & `kenken_server.c`)
* **Protocol:** Uses a custom binary packet structure (`NetPacket` via `union NetPayload`) over TCP to minimize bandwidth overhead.
* **Server Architecture:** Uses a non-blocking `select()` loop to manage up to 30 simultaneous client connections, ensuring thread-less concurrency.
* **LAN Discovery:** The client broadcasts a UDP `KENKEN_PING` to port `8889`. The server responds with `KENKEN_PONG`, allowing the client to auto-connect without manual IP input.

### 3. UI & Animation Rendering (`kenken_client.c`)
* Rendering is handled exclusively via `ncurses` color pairs and coordinate mapping.
* Features a custom animation loop using `napms()` for visual feedback, such as typing effects, matrix-style data decryption reveals, and "Danmaku" (flying text) processing during the game loop.

### 4. Data Persistence (`kenken_storage.c`)
* Uses binary serialization (`fread` / `fwrite`) to store user profiles, save states (`kenken_resume.dat`), and local/global leaderboards safely on the disk.
* Leaderboards automatically sync to the server when an online connection is established.

---

## Project Structure

```text
├── CMakeLists.txt      # Build configuration
├── kenken.h            # Core definitions, enums, packet structures
├── kenken_client.c     # Client UI, game loops, audio, and inputs
├── kenken_server.c     # TCP/UDP Server, room matchmaking, dashboard
├── kenken_logic.c      # Puzzle generation and validation algorithms
├── kenken_network.c    # Sockets wrapping and LAN UDP discovery
├── kenken_storage.c    # Save/load system, profiles, local leaderboards
├── img/                # Demo GIFs and screenshots
└── music/              # Directory for .mp3 BGM files
```