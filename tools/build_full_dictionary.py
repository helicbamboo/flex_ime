from __future__ import annotations

import json
import sys
import unicodedata
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[1]
VENDOR_DIR = PROJECT_ROOT / "tools" / "python_vendor"
STANDARD_CHARACTERS_PATH = (
    PROJECT_ROOT / "tools" / "reference" / "general_standard_characters.txt"
)
TGHZ_READINGS_PATH = (
    PROJECT_ROOT / "tools" / "reference" / "Unihan_Readings_TGHZ2013.txt"
)
OUTPUT_PATH = PROJECT_ROOT / "data" / "candidates.json"

sys.path.insert(0, str(VENDOR_DIR))

from pypinyin.contrib.tone_convert import to_normal  # noqa: E402
from pypinyin.pinyin_dict import pinyin_dict  # noqa: E402


STANDARD_CHARACTER_COUNT = 8105
LEVEL_BOUNDARIES = (3500, 6500, STANDARD_CHARACTER_COUNT)
INITIAL_PRIORITIES = {
    1: 100,
    2: 70,
    3: 40,
    0: 10,
}
NEXT_LOWER_PRIORITY = {
    100: 70,
    70: 40,
    40: 10,
    10: 0,
}


def is_chinese_character(codepoint: int) -> bool:
    if codepoint == 0x3007:
        return True
    name = unicodedata.name(chr(codepoint), "")
    return name.startswith("CJK UNIFIED IDEOGRAPH") or name.startswith(
        "CJK COMPATIBILITY IDEOGRAPH"
    )


def load_standard_characters() -> dict[str, tuple[int, int]]:
    lines = STANDARD_CHARACTERS_PATH.read_text(encoding="utf-8-sig").splitlines()
    characters = [line.strip() for line in lines if line.strip()]
    if len(characters) != STANDARD_CHARACTER_COUNT:
        raise RuntimeError(
            f"Expected {STANDARD_CHARACTER_COUNT} standard characters, "
            f"found {len(characters)}"
        )

    standard_characters: dict[str, tuple[int, int]] = {}
    for index, character in enumerate(characters):
        if len(character) != 1:
            raise RuntimeError(
                f"Invalid standard character at line {index + 1}: {character!r}"
            )
        if character in standard_characters:
            raise RuntimeError(f"Duplicate standard character: {character}")

        if index < LEVEL_BOUNDARIES[0]:
            level = 1
        elif index < LEVEL_BOUNDARIES[1]:
            level = 2
        else:
            level = 3
        standard_characters[character] = (level, index)
    return standard_characters


def normalize_reading(raw_reading: str) -> str:
    reading = to_normal(raw_reading).replace("ü", "v").lower()
    decomposed = unicodedata.normalize("NFKD", reading)
    return "".join(
        character for character in decomposed if not unicodedata.combining(character)
    )


def load_tghz_readings() -> dict[str, set[str]]:
    readings_by_character: dict[str, set[str]] = {}
    for line in TGHZ_READINGS_PATH.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue

        fields = line.split("\t")
        if len(fields) != 3 or fields[1] != "kTGHZ2013":
            raise RuntimeError(f"Unexpected kTGHZ2013 entry: {line!r}")

        character = chr(int(fields[0].removeprefix("U+"), 16))
        readings = readings_by_character.setdefault(character, set())
        for location_and_reading in fields[2].split():
            _, raw_reading = location_and_reading.split(":", 1)
            reading = normalize_reading(raw_reading)
            if reading:
                readings.add(reading)

    if len(readings_by_character) != STANDARD_CHARACTER_COUNT:
        raise RuntimeError(
            "Expected dictionary readings for "
            f"{STANDARD_CHARACTER_COUNT} characters, "
            f"found {len(readings_by_character)}"
        )
    return readings_by_character


def build_dictionary() -> list[dict[str, object]]:
    standard_characters = load_standard_characters()
    dictionary_readings = load_tghz_readings()
    if set(standard_characters) != set(dictionary_readings):
        raise RuntimeError(
            "The standard character list and kTGHZ2013 character set differ"
        )

    entries: list[tuple[int, int, int, dict[str, object]]] = []
    for codepoint in sorted(pinyin_dict):
        if not is_chinese_character(codepoint):
            continue

        character = chr(codepoint)
        standard_level, standard_order = standard_characters.get(
            character, (0, STANDARD_CHARACTER_COUNT + codepoint)
        )
        readings: list[str] = []
        for raw_reading in pinyin_dict[codepoint].split(","):
            reading = normalize_reading(raw_reading)
            if reading and reading not in readings:
                readings.append(reading)

        for reading_index, reading in enumerate(readings):
            priority = INITIAL_PRIORITIES[standard_level]
            if reading not in dictionary_readings.get(character, set()):
                # The dictionary check only changes the generated initial rank.
                # Afterwards this is an ordinary priority used by the normal
                # user-learning and ranking logic.
                priority = NEXT_LOWER_PRIORITY[priority]
            entries.append(
                (
                    standard_order,
                    codepoint,
                    reading_index,
                    {
                        "text": character,
                        "pinyin": reading,
                        "priority": priority,
                        "order": 0,
                        "standardLevel": standard_level,
                    },
                )
            )

    entries.sort(key=lambda entry: entry[:3])
    candidates = [entry[3] for entry in entries]
    for order, candidate in enumerate(candidates):
        candidate["order"] = order
    return candidates


def main() -> None:
    candidates = build_dictionary()
    document = {"version": 3, "candidates": candidates}
    OUTPUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT_PATH.write_text(
        json.dumps(document, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(
        f"Wrote {len(candidates)} character-reading entries "
        f"to {OUTPUT_PATH}"
    )


if __name__ == "__main__":
    main()
