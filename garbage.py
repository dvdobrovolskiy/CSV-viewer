import csv
import random
import string
import sys
from pathlib import Path


WORDS = [
    "alpha", "beta", "gamma", "delta", "omega", "system", "device", "sensor",
    "module", "cloud", "relay", "power", "signal", "status", "network", "data",
    "packet", "control", "matrix", "vector", "field", "random", "sample",
    "export", "import", "record", "value", "header", "binary", "serial",
    "message", "storage", "buffer", "result", "warning", "normal", "active",
    "passive", "quick", "brown", "fox", "lorem", "ipsum", "viewer", "entry"
]


def random_word(min_len=3, max_len=12) -> str:
    if random.random() < 0.7:
        return random.choice(WORDS)
    length = random.randint(min_len, max_len)
    return "".join(random.choices(string.ascii_lowercase, k=length))


def random_text(min_len=200, max_len=1000) -> str:
    target = random.randint(min_len, max_len)
    parts = []

    while len(" ".join(parts)) < target:
        r = random.random()
        if r < 0.80:
            parts.append(random_word())
        elif r < 0.92:
            parts.append(str(random.randint(0, 999999)))
        else:
            parts.append(random.choice(["-", "_", "/", ":", ".", ","]))

    text = " ".join(parts)
    return text[:target]


def random_cell(col_index: int) -> str:
    # Make one "heavy" text column, others lighter/random
    if col_index == 0:
        return str(random.randint(1, 10_000_000))
    elif col_index == 1:
        return random.choice(["new", "processing", "done", "error", "queued"])
    elif col_index == 2:
        return f"{random.uniform(-1000, 1000):.4f}"
    elif col_index == 3:
        return random_text(200, 1000)
    elif col_index == 4:
        return random.choice(["true", "false"])
    else:
        kind = random.randint(0, 4)
        if kind == 0:
            return str(random.randint(0, 1_000_000))
        elif kind == 1:
            return f"{random.uniform(0, 100000):.2f}"
        elif kind == 2:
            return random.choice(WORDS)
        elif kind == 3:
            return "".join(random.choices(string.ascii_letters + string.digits, k=random.randint(6, 20)))
        else:
            return random_text(20, 120)


def generate_csv(rows: int, cols: int, output_path: Path) -> None:
    if rows < 1:
        raise ValueError("rows must be >= 1")
    if cols < 1:
        raise ValueError("cols must be >= 1")

    headers = [f"col_{i+1}" for i in range(cols)]

    with output_path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(headers)

        for _ in range(rows):
            row = [random_cell(i) for i in range(cols)]
            writer.writerow(row)


def main():
    if len(sys.argv) < 3:
        print("Usage: python generate_csv.py <rows> <cols> [output.csv]")
        sys.exit(1)

    try:
        rows = int(sys.argv[1])
        cols = int(sys.argv[2])
    except ValueError:
        print("rows and cols must be integers")
        sys.exit(1)

    output = Path(sys.argv[3]) if len(sys.argv) >= 4 else Path("garbage.csv")

    try:
        generate_csv(rows, cols, output)
    except Exception as e:
        print(f"Error: {e}")
        sys.exit(1)

    print(f"CSV generated: {output.resolve()}")


if __name__ == "__main__":
    main()