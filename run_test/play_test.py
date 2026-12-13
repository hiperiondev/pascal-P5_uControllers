#!/usr/bin/env python3
"""Plays guess.pas through the console of the dummy HAL port and checks what the game says.

    python3 -I play_test.py RUNNER IMAGE.bin [IMAGE.map]

RUNNER is the runner of hal_mcu_ffi (build/hal_mcu_ffi/runvm_hal), IMAGE.bin the program that p5c compiled. The runner is started
as a child process, so the test uses what a person uses: the standard input and output of the process are UART 0 of
the HAL. The secret number is random, so the test finds it by bisection from the answers of the game.

Scenarios:
  1. invalid lines are refused, then the number is found by bisection and the score is stored in the NVM;
  2. a second run of the program reads that score back from the NVM, and `q` quits at once;
  3. seven wrong guesses end the round, and the game offers another one.
Exit status: 0 when every check passes, 1 otherwise.
"""
import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time

READ_TIMEOUT = 15.0  # seconds to wait for the game to answer
MAX_TRIES = 7

failures = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


class Game:
    """The program under test, with a pipe on each side of its console."""

    def __init__(self, runner, args, data_dir):
        env = dict(os.environ, HAL_DUMMY_DIR=data_dir, HAL_DUMMY_RESET="exit", HAL_DUMMY_UART0="stdio")
        env.pop("HAL_DUMMY_TRACE", None)
        self.proc = subprocess.Popen([runner, "--plain"] + args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, env=env)
        self.fd = self.proc.stdout.fileno()
        self.seen = ""  # everything that the game printed
        self.pending = ""  # what it printed since the last expect

    def send(self, line):
        self.proc.stdin.write((line + "\n").encode())
        self.proc.stdin.flush()

    def expect(self, pattern):
        """Reads the console until the regular expression matches; returns the match, or None on time-out."""
        deadline = time.monotonic() + READ_TIMEOUT
        while True:
            found = re.search(pattern, self.pending)
            if found:
                self.pending = self.pending[found.end():]
                return found
            left = deadline - time.monotonic()
            if left <= 0:
                return None
            ready, _, _ = select.select([self.fd], [], [], left)
            if not ready:
                return None
            data = os.read(self.fd, 4096)
            if not data:
                return None
            text = data.decode("ascii", "replace")
            self.seen += text
            self.pending += text

    def finish(self):
        """Closes the console and returns the exit status of the runner (None if it had to be killed)."""
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            return self.proc.wait(timeout=READ_TIMEOUT)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
            return None

    def stderr(self):
        return self.proc.stderr.read().decode("ascii", "replace")


PROMPT = r"Try (\d)/7> "
AGAIN = r"Play again\? \(y/n\) "


def bisect(game, prompt_read):
    """Finds the secret number from the answers of the game; returns (won, tries).

    prompt_read tells that the prompt of the first try was already read."""
    low, high = 1, 100
    for number in range(MAX_TRIES):
        if (number > 0 or not prompt_read) and game.expect(PROMPT) is None:
            return False, number
        guess = (low + high) // 2
        game.send(str(guess))
        answer = game.expect(r"(Correct! It was (\d+)\.)|(Too low\.)|(Too high\.)")
        if answer is None:
            return False, number + 1
        if answer.group(1):
            return int(answer.group(2)) == guess, number + 1
        if answer.group(3):
            low = guess + 1
        else:
            high = guess - 1
    return False, MAX_TRIES


def scenario_win_and_store(runner, args, data_dir):
    print("-- 1: invalid lines, a won round and the score in the NVM")
    game = Game(runner, args, data_dir)
    check(game.expect(r"=== Guess the number") is not None, "banner is printed on UART 0")
    check("Best score so far" not in game.seen, "no best score in an empty data directory")
    game.expect(PROMPT)
    for line, answer in (("abc", "Type a number"), ("", "Type a number"), ("0", "Out of range"),
                         ("101", "Out of range"), ("12x", "Type a number")):
        game.send(line)
        check(game.expect(re.escape(answer)) is not None, "line %r is refused: %s" % (line, answer))
        game.expect(PROMPT)
    won, tries = bisect(game, True)
    check(won, "the number is found by bisection in %d tries (limit %d)" % (tries, MAX_TRIES))
    check(game.expect(r"Tries: (\d+)") is not None, "the tries and the time are reported")
    check(game.expect(r"New best score!") is not None, "the first win is a new best score")
    check(game.expect(AGAIN) is not None, "another round is offered")
    game.send("n")
    check(game.expect(r"Bye\.") is not None, "the game says bye")
    check(game.finish() == 0, "the runner exits with status 0")
    return tries


def scenario_nvm(runner, args, data_dir, tries):
    print("-- 2: the best score survives a restart")
    game = Game(runner, args, data_dir)
    shown = game.expect(r"Best score so far: (\d+)")
    check(shown is not None, "the best score is read from the NVM")
    if shown:
        check(int(shown.group(1)) <= tries, "stored score %s is not worse than the tries played" % shown.group(1))
    game.expect(PROMPT)
    game.send("q")
    check(game.expect(r"Bye\.") is not None, "q quits")
    check(game.finish() == 0, "the runner exits with status 0")


def scenario_lose(runner, args, data_dir):
    print("-- 3: seven wrong guesses end the round")
    for attempt in range(6):  # a secret of 100 would make the guess below right: play on
        game = Game(runner, args, data_dir)
        game.expect(PROMPT)
        game.send("100")
        first = game.expect(r"(Correct! It was)|(Too high\.)")
        if first is None:
            break
        if first.group(1):  # the secret is 100: this round cannot be lost, start again
            game.send("n")
            game.finish()
            continue
        for _ in range(MAX_TRIES - 1):
            game.expect(PROMPT)
            game.send("100")
            game.expect(r"Too high\.")
        lost = game.expect(r"Out of tries\. It was (\d+)\.")
        check(lost is not None and int(lost.group(1)) < 100, "the round ends and the number is revealed")
        check(game.expect(AGAIN) is not None, "another round is offered")
        game.send("y")
        check(game.expect(PROMPT) is not None, "y starts a new round")
        game.send("q")
        check(game.expect(r"Bye\.") is not None, "q quits the second round")
        check(game.finish() == 0, "the runner exits with status 0")
        return
    check(False, "a round could be lost")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    runner, args = os.path.abspath(sys.argv[1]), [os.path.abspath(a) for a in sys.argv[2:]]
    data_dir = tempfile.mkdtemp(prefix="guess_nvm_")
    try:
        tries = scenario_win_and_store(runner, args, data_dir)
        scenario_nvm(runner, args, data_dir, tries)
        scenario_lose(runner, args, data_dir)
    finally:
        shutil.rmtree(data_dir, ignore_errors=True)
    if failures:
        print("\n%d check(s) failed" % len(failures))
        return 1
    print("\nall checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
