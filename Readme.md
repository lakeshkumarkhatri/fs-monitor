# Linux File System Activity and Integrity Monitor

## 1. Project Overview

The Linux File System Activity and Integrity Monitor is a C-based application developed for the Operating Systems course project.

It monitors filesystem activities in a selected Linux directory using the `inotify` mechanism. It records detected events, collects file metadata, calculates SHA-256 fingerprints, and checks file integrity against stored baseline records.

The main application also demonstrates:
- Process creation using `fork()`.
- Inter-process communication using pipes.
- Multithreading using POSIX threads.
- Event queue synchronization using mutex locks and condition variables.
- Separate logger process for writing activity logs.

Three additional programs demonstrate process management, multithreading, and mutex synchronization independently.

## 2. Project Features

- Directory validation and monitoring.
- Detection of file creation, modification, deletion, movement, and attribute changes.
- Timestamped activity logging.
- File metadata collection (size, permissions, owner ID, and modification time).
- SHA-256 file fingerprinting using OpenSSL.
- Baseline creation and loading.
- File integrity verification and alerts.
- Logger child process using `fork()` and pipes.
- Worker thread for event processing.
- Mutex and condition variable synchronization.
- Graceful shutdown using Ctrl+C.

## 3. Requirements

The project was developed and tested using:

- Ubuntu 26.04 LTS
- GCC compiler
- GNU Make
- OpenSSL development library
- POSIX threads
- Linux inotify support

Install the required development tools if they are not already installed:

```bash
sudo apt update
sudo apt install build-essential libssl-dev
```

## 4. Project Compilation

Clone the repository and navigate into the project directory:

```bash
git clone https://github.com/lakeshkumarkhatri/fs-monitor.git
cd fs-monitor
```

Compile all project programs:

```bash
make clean && make
```

The Makefile builds the following executables:

- `fsmonitor` – Main filesystem monitoring application.
- `process_demo` – Process creation and pipe communication demonstration.
- `thread_demo` – POSIX multithreading demonstration.
- `mutex_demo` – Mutex synchronization demonstration.

## 5. Running the Main Application

### A. Create a Test Directory

```bash
mkdir -p /tmp/fsmonitor-test
```

### B. Create a Baseline

To create baseline records for the target directory, run:

```bash
./fsmonitor --baseline /tmp/fsmonitor-test
```

The baseline information is stored locally in:

```text
data/baseline.dat
```

### C. Start Filesystem Monitoring

Run the main application with the directory you want to monitor:

```bash
./fsmonitor /tmp/fsmonitor-test
```

The application will:
1. Validate the selected directory.
2. Load existing baseline records.
3. Start the logger child process.
4. Start the event-processing worker thread.
5. Initialize inotify and register the directory watch.
6. Monitor filesystem activities.
7. Record events and relevant file information.

### D. Stop Monitoring

Press:

```text
Ctrl + C
```

The application will stop monitoring, terminate the worker thread, close the communication pipe, and allow the logger process to exit cleanly.

## 6. Viewing Activity Logs and Baseline Data

Activity logs are written locally to:

```text
logs/activity.log
```

To view the activity log:

```bash
cat logs/activity.log
```

To view the baseline records:

```bash
cat data/baseline.dat
```

The activity log contains detected filesystem events, timestamps, metadata information, and integrity alerts.

## 7. Running the Demonstration Programs

The project includes three separate programs for demonstrating Operating Systems concepts.

### A. Process Management Demo

```bash
./process_demo
```

Demonstrates:
- `fork()` for creating a child process.
- `pipe()` for communication between processes.
- `waitpid()` for waiting for child process termination.

### B. Multithreading Demo

```bash
./thread_demo
```

Demonstrates:
- POSIX thread creation.
- Concurrent execution of monitoring and logging tasks.
- Thread completion and joining.

### C. Mutex Synchronization Demo

```bash
./mutex_demo
```

Demonstrates:
- Mutex lock and unlock operations.
- Protection of a shared counter.
- Prevention of race conditions.

The expected counter value is:

```text
Expected counter value: 200000
Actual counter value:   200000
```

## 8. Testing the Main Application

While the monitor is running, open another terminal and perform filesystem operations inside the monitored directory.

Create a file:

```bash
echo "Testing filesystem monitor" > /tmp/fsmonitor-test/test.txt
```

Modify the file:

```bash
echo "File modified" >> /tmp/fsmonitor-test/test.txt
```

Change file permissions:

```bash
chmod 600 /tmp/fsmonitor-test/test.txt
```

Rename the file:

```bash
mv /tmp/fsmonitor-test/test.txt /tmp/fsmonitor-test/renamed.txt
```

Delete the file:

```bash
rm /tmp/fsmonitor-test/renamed.txt
```

Observe the terminal output and activity log to verify the detected events.

## 9. Cleaning Compiled Programs

To remove the generated executables:

```bash
make clean
```

This removes the compiled programs but does not delete your source code, local baseline data, or activity logs.

## 10. Project Structure

```text
fs-monitor/
├── src/
│   ├── main.c
│   ├── process_demo.c
│   ├── thread_demo.c
│   └── mutex_demo.c
├── .gitignore
├── Makefile
└── Readme.md
```

Compiled binaries (`fsmonitor`, `process_demo`, `thread_demo`, `mutex_demo`) and runtime artifacts (`data/baseline.dat`, `logs/activity.log`) are generated locally and excluded by `.gitignore`.

## 11. Notes

- Run the application on a Linux system that supports inotify and POSIX threads.
- The main application monitors the selected directory; recursive monitoring of all subdirectories is not currently provided.
- Create the baseline before performing integrity verification.
- The baseline file is a reference record and is not designed to be tamper-proof.
- The activity log and baseline data are stored locally inside the project directory.

## 12. Project Information

**Project Title:** Linux File System Activity and Integrity Monitor Using C

**Course:** Operating Systems

**Team:** Kernel Guardians

**Team Members:**
- Lakesh Kumar
- Sheraz Ahmed
- Zaheer Abbas

**Environment:** Ubuntu Linux, C, GCC, OpenSSL, Linux inotify, and POSIX threads.