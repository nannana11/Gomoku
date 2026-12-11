"""Paired, opt-in Gomoku strength cases E01–E05 with raw game and timing evidence."""

import argparse
import contextlib
import csv
import hashlib
import json
import math
import os
import platform
from pathlib import Path
from queue import Empty, Queue
import random
import shutil
import statistics
import subprocess
import tempfile
from threading import Thread


REPO = Path(__file__).resolve().parents[1]
HISTORICAL = 'ed86b41'
BOARD_SIZE = 15
BOARD_CELLS = BOARD_SIZE ** 2
EASY, MEDIUM, HARD = range(3)
BLACK, WHITE = 1, 2
DIRECTIONS = ((1, 0), (0, 1), (1, 1), (1, -1))


def git(*args):
    return subprocess.check_output(['git', *args], cwd=REPO)


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def cpu_name():
    if os.name == 'nt':
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'HARDWARE\DESCRIPTION\System\CentralProcessor\0') as key:
            return winreg.QueryValueEx(key, 'ProcessorNameString')[0]
    return platform.processor() or platform.machine()


class Engine:
    def __init__(self, executable, model, log):
        self.output = Queue()
        self.stderr = log.open('w', encoding='utf-8')
        self.process = subprocess.Popen(
            [str(executable), str(model)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=self.stderr, text=True, encoding='utf-8', errors='replace', creationflags=(
                subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0))
        self.reader = Thread(target=self.read_lines, daemon=True)
        self.reader.start()
        try:
            ready = self.read(15)
            if not ready.startswith('READY '):
                raise RuntimeError(ready)
            self.compiler = ready.removeprefix('READY ')
        except Exception:
            self.close()
            raise

    def read_lines(self):
        try:
            for line in self.process.stdout:
                self.output.put(line.rstrip('\r\n'))
        finally:
            self.output.put(None)

    def read(self, timeout):
        try:
            line = self.output.get(timeout=timeout)
        except Empty:
            self.process.kill()
            self.process.wait()
            raise TimeoutError('The engine process did not return before the harness timeout.') from None
        if line is None:
            raise RuntimeError('The engine process closed the response stream.')
        return line

    def think(self, board, player, difficulty, budget, prior):
        cells = ''.join(str(cell) for cell in board)
        self.process.stdin.write(f'{player} {difficulty} {budget} {int(prior)} {cells}\n')
        self.process.stdin.flush()
        fields = self.read(max(5, 3 * budget / 1000 + 1)).split()
        if len(fields) == 7 and fields[0] == 'OK':
            row, col, elapsed, nodes, depth = map(int, (*fields[1:3], *fields[4:]))
            return True, row, col, float(fields[3]), elapsed, nodes, None if depth < 0 else depth
        if len(fields) == 4 and fields[0] == 'REJECT':
            return False, -1, -1, float(fields[1]), int(fields[2]), int(fields[3]), None
        raise RuntimeError('Unexpected engine response: ' + ' '.join(fields))

    def close(self):
        if self.process.poll() is None:
            try:
                self.process.stdin.write('STOP\n')
                self.process.stdin.flush()
                self.process.wait(timeout=2)
            except (OSError, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait()
        self.reader.join(timeout=2)
        self.process.stdin.close()
        self.process.stdout.close()
        self.stderr.close()


def build_puct(args, directory):
    revision = git('rev-parse', f'{args.history_revision}^{{commit}}').decode().strip()
    for name in ('gomoku_ai.h', 'onnx_gomoku_ai.cpp'):
        (directory / name).write_bytes(git('show', f'{revision}:external/gomoku_ai/{name}'))
    worker = directory / 'strength_benchmark_engine.cpp'
    shutil.copyfile(REPO / 'tests/strength_benchmark_engine.cpp', worker)
    sdk = args.ort_sdk.resolve()
    executable = directory / 'strength_puct.exe'
    command = [str(args.history_compiler.resolve()), '-std=c++17', '-O3', '-DNDEBUG', '-municode',
               '-DGOMOKU_STRENGTH_HISTORY=1', '-I', str(directory), '-isystem', str(sdk / 'include'),
               str(worker), str(directory / 'onnx_gomoku_ai.cpp'),
               str(sdk / 'lib/onnxruntime.lib'), '-o', str(executable)]
    subprocess.run(command, cwd=directory, check=True)
    for name in ('onnxruntime.dll', 'onnxruntime_providers_shared.dll'):
        library = sdk / 'lib' / name
        if library.is_file():
            shutil.copyfile(library, directory / name)
    return executable, revision


def coordinate(point):
    row, col = divmod(point, BOARD_SIZE)
    return chr(ord('A') + col) + str(row + 1)


def index(name):
    return (int(name[1:]) - 1) * BOARD_SIZE + ord(name[0]) - ord('A')


def chains(board, point, player):
    row, col = divmod(point, BOARD_SIZE)
    for dr, dc in DIRECTIONS:
        count = 1
        ends = []
        for sign in (-1, 1):
            r, c = row + sign * dr, col + sign * dc
            while 0 <= r < BOARD_SIZE and 0 <= c < BOARD_SIZE and board[r * BOARD_SIZE + c] == player:
                count += 1
                r, c = r + sign * dr, c + sign * dc
            length = 0
            while length < 2 and 0 <= r < BOARD_SIZE and 0 <= c < BOARD_SIZE and board[r * BOARD_SIZE + c] == 0:
                length += 1
                r, c = r + sign * dr, c + sign * dc
            ends.append(length)
        yield count, ends


def wins(board, point, player):
    return any(count >= 5 for count, _ in chains(board, point, player))


def answers(board, player, goal):
    openings = []
    for point, cell in enumerate(board):
        if cell:
            continue
        if goal == 'win' and wins(board, point, player) or goal == 'block' and wins(board, point, 3 - player):
            openings.append(point)
        if goal in ('win', 'block'):
            continue
        live_threes = open_fours = closed_fours = 0
        for count, ends in chains(board, point, player):
            live_threes += count == 3 and min(ends) > 0 and max(ends) == 2
            open_fours += count == 4 and min(ends) > 0
            closed_fours += count == 4 and min(ends) == 0 and max(ends) > 0
        qualifies = {
            'open-four': open_fours > 0, 'closed-four': closed_fours > 0,
            'double-three': live_threes >= 2, 'four-three': open_fours + closed_fours > 0 and live_threes > 0,
            'double-four': open_fours + closed_fours >= 2,
        }
        if qualifies[goal]:
            openings.append(point)
    return openings


# The listed answers are checked by an independent line scan before any engine call.
# Shape cases ask for creation of the specified pattern, not a global forced-win proof.
TACTICS = (
    ('活三延伸', 'H8 I8 J8', 'B2 D2 F2', BLACK, 'open-four', 'G8 K8'),
    ('眠三延伸', 'E4 F4 G4', 'D4 B2 D2', BLACK, 'closed-four', 'H4'),
    ('防冲四', 'E8 F8 G8 H8', 'D8 B2 D2', WHITE, 'block', 'I8'),
    ('活四成五', 'E8 F8 G8 H8', 'B2 D2 F2 H2', BLACK, 'win', 'D8 I8'),
    ('双活三', 'G8 I8 H7 H9', 'B2 D2 F2 J2', BLACK, 'double-three', 'H8'),
    ('四三', 'E8 F8 G8 H7 H9', 'D8 B2 D2 F2 J2', BLACK, 'four-three', 'H8'),
    ('双四', 'E8 F8 G8 H5 H6 H7', 'D8 H4 B2 D2 F2 J2', BLACK, 'double-four', 'H8'),
    ('边缘成五', 'A1 B1 C1 D1', 'B3 D3 F3 H3', BLACK, 'win', 'E1'),
    ('连续防守', 'E8 F8 G8 H8 E4 F4 G4', 'D8 D4 B2 D2 F2 J2', WHITE, 'block', 'I8'),
)


def fixed_position(black, white, player):
    board = [0] * BOARD_CELLS
    for side, coordinates in ((BLACK, black), (WHITE, white)):
        for name in coordinates.split():
            point = index(name)
            assert board[point] == 0
            board[point] = side
    assert board.count(BLACK) - board.count(WHITE) == player - BLACK
    assert not any(wins(board, point, side) for point, side in enumerate(board) if side)
    return board


def engine_call(engine, board, player, difficulty, budget, prior):
    row = col = -1
    point = None
    wall = elapsed = nodes = depth = None
    try:
        accepted, row, col, wall, elapsed, nodes, depth = engine.think(board, player, difficulty, budget, prior)
        if 0 <= row < BOARD_SIZE and 0 <= col < BOARD_SIZE:
            point = row * BOARD_SIZE + col
        valid = point is not None and board[point] == 0
        error = None if accepted and valid else ('illegal_move' if accepted else 'engine_rejected')
    except TimeoutError:
        error = 'harness_timeout'
    except (OSError, RuntimeError, ValueError) as reason:
        error = 'engine_error: ' + str(reason)

    return point, {
        'player': player, 'difficulty': difficulty, 'budget_ms': budget, 'use_policy_prior': prior,
        'board': ''.join(map(str, board)), 'row': row, 'col': col, 'wall_ms': wall,
        'elapsed_ms': elapsed, 'search_nodes': nodes, 'completed_depth': depth, 'error': error,
        'over_budget': (wall is not None and wall > budget) or error == 'harness_timeout',
    }


def openings_for(pairs, seed):
    rng = random.Random(seed)
    neighborhood = [row * BOARD_SIZE + col for row in range(5, 10) for col in range(5, 10)
                    if (row, col) != (7, 7)]
    openings = []
    seen = set()
    while len(openings) < pairs:
        opening = [index('H8'), *rng.sample(neighborhood, 3)]
        board_key = (opening[2], *sorted((opening[1], opening[3])))
        if board_key not in seen:
            seen.add(board_key)
            openings.append(opening)
    return openings


def play(opening, paired_index, a_colour, engines, settings, budget):
    board = [0] * BOARD_CELLS
    for move, point in enumerate(opening):
        board[point] = 1 + move % 2
    game = {'pair': paired_index, 'a_colour': a_colour, 'opening': [coordinate(point) for point in opening],
            'result': 'draw', 'moves': []}
    for ply in range(len(opening), BOARD_CELLS):
        player = 1 + ply % 2
        side = 0 if player == a_colour else 1
        difficulty, prior = settings[side]
        point, record = engine_call(engines[side], board, player, difficulty, budget, prior)
        record.update(ply=ply + 1, competitor='A' if side == 0 else 'B')
        game['moves'].append(record)
        if record['error']:
            game['result'] = 'aborted'
            break
        board[point] = player
        if wins(board, point, player):
            game['result'] = 'win' if side == 0 else 'loss'
            break
    return game


def paired(experiment, settings, engines, openings, budget):
    games = []
    for pair_index, opening in enumerate(openings, start=1):
        for a_colour in (BLACK, WHITE):
            game = play(opening, pair_index, a_colour, engines, settings, budget)
            games.append(game)
            print(f"{experiment} pair {pair_index}, A={'BLACK' if a_colour == BLACK else 'WHITE'}: "
                  f"{game['result']} ({len(game['moves'])} engine moves)", flush=True)
    return games


def test_tactics(engine, budget):
    results = []
    for name, black, white, player, goal, annotated in TACTICS:
        board = fixed_position(black, white, player)
        expected = set(map(index, annotated.split()))
        computed = set(answers(board, player, goal))
        if expected != computed or (goal == 'block' and len(computed) != 1):
            raise ValueError(f'{name} fixture mismatch: {annotated} vs {[coordinate(p) for p in sorted(computed)]}')
        if goal == 'block' and answers(board, player, 'win'):
            raise ValueError(f'{name} has a winning answer that supersedes the defence.')
        for step in (1, 2) if name == '连续防守' else (1,):
            point, record = engine_call(engine, board, player, HARD, budget, True)
            passed = record['error'] is None and point in expected
            record.update(case=name, step=step, goal=goal, passed=passed,
                          answer=[coordinate(p) for p in sorted(expected)])
            results.append(record)
            if name == '连续防守' and step == 1:
                # Construct the second puzzle from the verified correct first response.
                board[index('I8')] = WHITE
                board[index('H4')] = BLACK
                expected = {index('I4')}
                assert set(answers(board, player, 'block')) == expected
                assert not answers(board, player, 'win')
    return results


def metrics(moves):
    times = sorted(move['wall_ms'] for move in moves if move['wall_ms'] is not None)
    depths = [move['completed_depth'] for move in moves if move['completed_depth'] is not None]
    nodes = [move['search_nodes'] for move in moves if move['search_nodes'] is not None]
    return {
        'calls': len(moves), 'mean_wall_ms': statistics.fmean(times) if times else None,
        'p95_wall_ms': times[math.ceil(0.95 * len(times)) - 1] if times else None,
        'max_wall_ms': max(times, default=None), 'over_budget': sum(move['over_budget'] for move in moves),
        'illegal_moves': sum(move['error'] == 'illegal_move' for move in moves),
        'rejected': sum(move['error'] == 'engine_rejected' for move in moves),
        'harness_timeouts': sum(move['error'] == 'harness_timeout' for move in moves),
        'engine_errors': sum(bool(move['error'] and move['error'].startswith('engine_error:')) for move in moves),
        'search_nodes': sum(nodes), 'mean_search_nodes': statistics.fmean(nodes) if nodes else None,
        'depth_counts': {depth: depths.count(depth) for depth in sorted(set(depths))},
    }


def summarize(games):
    counts = {result: sum(game['result'] == result for game in games)
              for result in ('win', 'loss', 'draw', 'aborted')}
    valid = sum(counts[key] for key in ('win', 'loss', 'draw'))
    counts['a_score_win_plus_half_draw'] = (counts['win'] + counts['draw'] / 2) / valid if valid else None
    counts['a_win_rate'] = counts['win'] / valid if valid else None
    counts['sides'] = {label: metrics([move for game in games for move in game['moves'] if move['competitor'] == label])
                       for label in ('A', 'B')}
    return counts


def write_csv(path, records):
    fields = list(dict.fromkeys(key for record in records for key in record))
    with path.open('w', newline='', encoding='utf-8-sig') as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        writer.writerows(records)


def write_results(output, evidence):
    (output / 'benchmark.json').write_text(json.dumps(evidence, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    games = []
    turns = []
    for group, result in evidence['matches'].items():
        for game in result['games']:
            fields = dict(experiment=group, pair=game['pair'], a_colour=game['a_colour'])
            games.append(dict(fields, opening=' '.join(game['opening']), result=game['result'], calls=len(game['moves'])))
            turns.extend(dict(fields, **move) for move in game['moves'])
    write_csv(output / 'games.csv', games)
    write_csv(output / 'moves.csv', turns)
    write_csv(output / 'tactics.csv', evidence['tactics'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--engine', type=Path, required=True)
    parser.add_argument('--model', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--pairs', type=int, default=1, help='Paired openings per group. 50 means 100 games.')
    parser.add_argument('--seed', type=int, default=124)
    parser.add_argument('--budget-ms', type=int, default=100)
    parser.add_argument('--groups', nargs='+', choices=['E01', 'E02', 'E03', 'E04', 'E05'],
                        default=['E01', 'E02', 'E03', 'E04', 'E05'])
    parser.add_argument('--history-compiler', type=Path, help='Windows MinGW g++.exe. Builds pinned PUCT for E01.')
    parser.add_argument('--ort-sdk', type=Path, help='ONNX Runtime SDK used to build the historical runner.')
    parser.add_argument('--history-revision', default=HISTORICAL)
    args = parser.parse_args()
    if not 1 <= args.pairs <= 1000 or not 1 <= args.budget_ms <= 60000:
        parser.error('Use 1–1000 pairs and a time budget of 1–60000 ms.')
    args.output.mkdir(parents=True, exist_ok=True)
    openings = openings_for(args.pairs, args.seed)
    process_path = args.engine.resolve(strict=True)
    model = args.model.resolve(strict=True)
    evidence = {
        'model_sha256': digest(model), 'engine_sha256': digest(process_path),
        'commit': git('rev-parse', 'HEAD').decode().strip(),
        'tracked_diff_sha256': hashlib.sha256(git('diff', '--binary', 'HEAD')).hexdigest(),
        'runner_sha256': digest(REPO / 'tests/strength_benchmark_engine.cpp'),
        'harness_sha256': digest(Path(__file__)), 'cpu': cpu_name(), 'platform': platform.platform(),
        'opening_seed': args.seed, 'openings': [[coordinate(p) for p in opening] for opening in openings],
        'time_budget_ms_per_move': args.budget_ms, 'pairs_per_group': args.pairs,
        'historical': {}, 'matches': {}, 'tactics': [],
    }
    current_runtime = process_path.parent / 'onnxruntime.dll'
    if current_runtime.is_file():
        evidence['runtime_sha256'] = digest(current_runtime)

    with contextlib.ExitStack() as stack:
        try:
            current = Engine(process_path, model, args.output / 'alpha-stderr.log')
            stack.callback(current.close)
            evidence['compiler'] = current.compiler
            historical = None
            if 'E01' in args.groups:
                if args.history_compiler and args.ort_sdk:
                    try:
                        directory = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix='gomoku-puct-')))
                        binary, revision = build_puct(args, directory)
                        historical = Engine(binary, model, args.output / 'puct-stderr.log')
                        stack.callback(historical.close)
                        evidence['historical'] = {'revision': revision, 'compiler': historical.compiler,
                                                  'engine_sha256': digest(binary)}
                        runtime = directory / 'onnxruntime.dll'
                        if runtime.is_file() and 'runtime_sha256' in evidence:
                            same_runtime = digest(runtime) == evidence['runtime_sha256']
                            evidence['historical']['same_adjacent_runtime'] = same_runtime
                            if not same_runtime:
                                evidence['historical']['unavailable'] = 'Adjacent ONNX Runtime DLLs differ.'
                                historical = None
                    except (OSError, RuntimeError, TimeoutError, subprocess.CalledProcessError) as error:
                        evidence['historical'] = {'unavailable': str(error)}
                else:
                    evidence['historical'] = {'unavailable': 'Set --history-compiler and --ort-sdk to build PUCT.'}

            cases = {
                'E01': ('Alpha-Beta HARD', 'historical PUCT HARD', (current, historical), ((HARD, True), (HARD, True))),
                'E02': ('HARD', 'MEDIUM', (current, current), ((HARD, True), (MEDIUM, True))),
                'E03': ('MEDIUM', 'EASY', (current, current), ((MEDIUM, True), (EASY, True))),
                'E04': ('HARD with policy prior', 'HARD without policy prior', (current, current),
                        ((HARD, True), (HARD, False))),
            }
            for group in args.groups:
                if group == 'E05':
                    evidence['tactics'] = test_tactics(current, args.budget_ms)
                    passed = sum(record['passed'] for record in evidence['tactics'])
                    print(f"E05 {passed}/{len(evidence['tactics'])} fixed answers matched", flush=True)
                else:
                    first, second, engines, settings = cases[group]
                    if not engines[1]:
                        print(f"{group} skipped: {evidence['historical']['unavailable']}", flush=True)
                    games = paired(group, settings, engines, openings, args.budget_ms) if engines[1] else []
                    evidence['matches'][group] = {'a': first, 'b': second, 'settings': settings,
                                                  'games': games, 'summary': summarize(games)}
                write_results(args.output, evidence)
        finally:
            write_results(args.output, evidence)


if __name__ == '__main__':
    main()
