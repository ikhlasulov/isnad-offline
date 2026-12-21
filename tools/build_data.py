#!/usr/bin/env python3
"""Normalize raw isnad.link book JSON into data/books.json and data/books/NNN.json.

Canonical reading order:
    - sections are traversed depth-first by sort_order (the raw arrays are
      database rows in arbitrary order);
    - hadiths inside a section are ordered by sort_order;
    - books are ordered by the catalog's sort order.

HTML from body fields is converted to plain text paragraphs. Unsupported
Quranic signs and salawat ligatures are replaced with readable equivalents
that Tahoma can render.
"""
from __future__ import annotations

import argparse
import collections
import html
import json
import re
import sys
import time
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "raw"
DATA = ROOT / "data"

WS_RE = re.compile(r"\s+")
TAG_RE = re.compile(r"</?[a-zA-Z][^>]*>")

QURAN_SIGNS = {
    0x06D6: "صلى",
    0x06D7: "قلى",
    0x06D8: "لازم",
    0x06D9: "لا",
    0x06DA: "ج",
    0x06DB: "…",
    0x06DC: "س",
    0x06E9: "سجدة",
}
STRIP_CHARS = {0x200B, 0x200C, 0x200D, 0x200E, 0x200F, 0xFEFF, 0x202A,
               0x202B, 0x202C, 0x00AD}
SALAWAT_RU = "мир ему и благословение Аллаха"
JALLA_RU = "велик Его величие"
SALAWAT_AR = "صلى الله عليه وسلم"
JALLA_AR = "جل جلاله"

SALAWAT_TOKEN = "\x01"
OPEN_BEFORE_SALAWAT = set("([{«‹„“\"'")
NO_COMMA_BEFORE_SALAWAT = set(":;—–-.!?…")
CLOSE_AFTER_SALAWAT = set(".,;:!?…)]}»›”\"'—–-([{«‹„“")
OPENING_AFTER_SALAWAT = set("([{«‹„“")
TIGHT_PUNCTUATION = set(".,;:!?…)]}»›”\"'")



_OPEN_BRACKETS = "([{\u00ab\u2039"
_CLOSE_BRACKETS = ")]}\u00bb\u203a"
_MATCH_OPEN = {")": "(", "]": "[", "}": "{", "\u00bb": "\u00ab", "\u203a": "\u2039"}
_MATCH_CLOSE = {"(": ")", "[": "]", "{": "}", "\u00ab": "\u00bb", "\u2039": "\u203a"}


def _bracket_balance_score(line: str, flip_ornate: bool) -> int:
    stack: list[str] = []
    bad = 0
    for ch in line:
        if ch == "\ufd3e":
            ch = ")" if flip_ornate else "("
        elif ch == "\ufd3f":
            ch = "(" if flip_ornate else ")"
        if ch in _OPEN_BRACKETS:
            stack.append(ch)
        elif ch in _CLOSE_BRACKETS:
            if stack and stack[-1] == _MATCH_OPEN[ch]:
                stack.pop()
            else:
                bad += 1
    return bad + len(stack)


def _normalize_bracket_line(line: str) -> str:
    flip = False
    if "\ufd3e" in line or "\ufd3f" in line:
        score_a = _bracket_balance_score(line, False)
        score_b = _bracket_balance_score(line, True)
        if score_b < score_a:
            flip = True
        elif score_a == score_b:
            pos_e = line.find("\ufd3e")
            pos_f = line.find("\ufd3f")
            first_is_e = pos_e >= 0 and (pos_f < 0 or pos_e < pos_f)
            flip = not first_is_e

    mapped: list[str] = []
    for ch in line:
        if ch == "\ufd3e":
            mapped.append(")" if flip else "(")
        elif ch == "\ufd3f":
            mapped.append("(" if flip else ")")
        else:
            mapped.append(ch)
    ascii_line = "".join(mapped)

    stack: list[tuple[str, int]] = []
    keep = [False] * len(ascii_line)
    replaced = list(ascii_line)
    for i, ch in enumerate(ascii_line):
        if ch in _OPEN_BRACKETS:
            stack.append((ch, i))
            continue
        if ch not in _CLOSE_BRACKETS:
            continue
        want = _MATCH_OPEN[ch]
        found = -1
        for k in range(len(stack) - 1, -1, -1):
            if stack[k][0] == want:
                found = k
                break
        if found >= 0:
            opener = stack[found]
            del stack[found:]
            keep[opener[1]] = True
            keep[i] = True
        elif stack:
            opener = stack.pop()
            replaced[i] = _MATCH_CLOSE[opener[0]]
            keep[opener[1]] = True
            keep[i] = True

    clean: list[str] = []
    for i, ch in enumerate(ascii_line):
        if ch in _OPEN_BRACKETS or ch in _CLOSE_BRACKETS:
            if not keep[i]:
                continue
            ch = replaced[i]
        clean.append(ch)
    return "".join(clean)


def normalize_brackets_text(text: str) -> str:
    out: list[str] = []
    start = 0
    while start <= len(text):
        end = start
        while end < len(text) and text[end] not in "\r\n":
            end += 1
        out.append(_normalize_bracket_line(text[start:end]))
        if end >= len(text):
            break
        out.append(text[end])
        start = end + 1
    return "".join(out)

def apply_salawat_punctuation(text: str) -> str:
    """Set off the Russian salawat phrase with commas as an appositive.

    "Посланник Аллаха ﷺ сказал" becomes
    "Посланник Аллаха, мир ему и благословение Аллаха, сказал";
    commas are omitted next to existing punctuation and brackets.
    """
    if SALAWAT_TOKEN not in text:
        return text
    segments = text.split(SALAWAT_TOKEN)
    out = segments[0]
    for seg in segments[1:]:
        left = out.rstrip()
        prev = left[-1] if left else ""
        right = seg.lstrip()
        nxt = right[0] if right else ""
        add_lead = (bool(prev) and prev != ","
                    and prev not in OPEN_BEFORE_SALAWAT
                    and prev not in NO_COMMA_BEFORE_SALAWAT)
        add_trail = bool(nxt) and nxt != "," and nxt not in CLOSE_AFTER_SALAWAT
        if add_lead:
            out = left + ", "
        elif prev and prev not in OPEN_BEFORE_SALAWAT:
            out = left + " "
        else:
            out = left
        out += SALAWAT_RU
        if add_trail:
            out += ","
            if seg and not seg[0].isspace():
                out += " "
            out += seg
        elif nxt in TIGHT_PUNCTUATION:
            out += seg.lstrip()
        elif nxt in OPENING_AFTER_SALAWAT and seg and not seg[0].isspace():
            out += " " + seg
        else:
            out += seg
    return WS_RE.sub(" ", out).strip()


def sanitize_russian(text: str) -> str:
    out: list[str] = []
    for ch in text:
        cp = ord(ch)
        if cp in STRIP_CHARS:
            continue
        if cp == 0xFDFA:
            out.append(SALAWAT_TOKEN)
        elif cp == 0xFDFB:
            out.append(JALLA_RU)
        elif cp in QURAN_SIGNS:
            out.append(QURAN_SIGNS[cp])
        elif 0x06D6 <= cp <= 0x06ED:
            continue
        elif cp == 0x00A0:
            out.append(" ")
        else:
            out.append(ch)
    return normalize_brackets_text(
        apply_salawat_punctuation(WS_RE.sub(" ", "".join(out)).strip()))


def sanitize_arabic(text: str) -> str:
    out: list[str] = []
    for ch in text:
        cp = ord(ch)
        if cp in STRIP_CHARS:
            continue
        if cp == 0xFDFA:
            out.append(SALAWAT_AR)
        elif cp == 0xFDFB:
            out.append(JALLA_AR)
        elif cp in QURAN_SIGNS:
            out.append(QURAN_SIGNS[cp])
        elif 0x06D6 <= cp <= 0x06ED:
            continue
        elif cp == 0x00A0:
            out.append(" ")
        else:
            out.append(ch)
    return normalize_brackets_text(WS_RE.sub(" ", "".join(out)).strip())


class BlockTextParser(HTMLParser):
    BLOCK_TAGS = {"p", "div", "blockquote", "li", "ul", "ol", "table", "tr",
                  "h1", "h2", "h3", "h4", "h5", "h6", "section", "article"}

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.parts: list[str] = []
        self.skip_depth = 0

    def handle_starttag(self, tag: str, attrs) -> None:
        tag = tag.lower()
        if tag in ("script", "style"):
            self.skip_depth += 1
            return
        if tag in self.BLOCK_TAGS or tag == "br":
            self.parts.append("\n")

    def handle_startendtag(self, tag: str, attrs) -> None:
        if tag.lower() in ("br", "hr"):
            self.parts.append("\n")

    def handle_endtag(self, tag: str) -> None:
        tag = tag.lower()
        if tag in ("script", "style"):
            if self.skip_depth:
                self.skip_depth -= 1
            return
        if tag in self.BLOCK_TAGS:
            self.parts.append("\n")

    def handle_data(self, data: str) -> None:
        if not self.skip_depth:
            self.parts.append(data)

    def text(self) -> str:
        return "".join(self.parts)


def normalize_space(text: str) -> str:
    text = text.replace("\u00a0", " ").replace("\u200b", "")
    return WS_RE.sub(" ", text).strip()


def html_to_paragraphs(value: str | None, sanitizer) -> list[str]:
    if not value:
        return []
    parser = BlockTextParser()
    try:
        parser.feed(str(value))
        parser.close()
        raw = parser.text()
    except Exception:  # noqa: BLE001
        raw = html.unescape(TAG_RE.sub(" ", str(value)))
    # Convert CRLF/CR and split on line/block boundaries.
    raw = raw.replace("\r\n", "\n").replace("\r", "\n")
    result: list[str] = []
    for chunk in raw.split("\n"):
        cleaned = sanitizer(normalize_space(chunk))
        if cleaned:
            result.append(cleaned)
    return result


def html_to_inline(value: str | None, sanitizer) -> str:
    paras = html_to_paragraphs(value, sanitizer)
    return sanitizer(normalize_space(" ".join(paras)))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", help="comma-separated catalog positions (debug)")
    args = ap.parse_args()
    only = None
    if args.only:
        only = {int(x) for x in args.only.split(",") if x.strip()}

    library_path = RAW / "library.json"
    if not library_path.exists():
        print("raw/library.json not found; run tools/fetch_data.py first", file=sys.stderr)
        return 1
    library = json.loads(library_path.read_text(encoding="utf-8"))
    # Display order: the most widely read collections first (Kutub as-Sitta
    # in their traditional order, then Riyad as-Salihin, Arba'un an-Nawawi
    # and Silsila as-Sahiha).
    preferred_order = [
        "sahih-al-buhari.json",
        "sahih-muslim.json",
        "sunan-abi-daud.json",
        "sunan-at-tirmizi.json",
        "sunan-an-nasai.json",
        "sunan-ibn-madzhah.json",
        "rijad-as-salihin.json",
        "al-arba-una-an-navavijja.json",
        "silsilya-al-ahadis-as-sahiha.json",
    ]
    order_index = {name: i for i, name in enumerate(preferred_order)}
    books_catalog = sorted(
        library.get("books", []),
        key=lambda b: (
            order_index.get(str(b.get("file", "")), len(preferred_order)),
            int(b.get("o", 0)),
            str(b.get("t", "")),
        ),
    )

    DATA.mkdir(parents=True, exist_ok=True)
    (DATA / "books").mkdir(parents=True, exist_ok=True)

    books_meta: list[dict] = []
    sections_meta: list[dict] = []
    problems: list[str] = []
    totals = collections.Counter()
    stats_books: list[dict] = []

    for catalog_index, entry in enumerate(books_catalog, start=1):
        if only is not None and catalog_index not in only:
            continue
        filename = entry.get("file", "")
        raw_path = RAW / filename
        if not raw_path.exists():
            print(f"missing raw book file: {raw_path}", file=sys.stderr)
            return 1
        raw = json.loads(raw_path.read_text(encoding="utf-8"))
        book_raw = raw.get("book", {})
        raw_sections = raw.get("sections", []) or []
        raw_hadiths = raw.get("hadiths", []) or []

        section_by_id = {str(s.get("id")): s for s in raw_sections}
        children: dict[str | None, list[dict]] = collections.defaultdict(list)
        for section in raw_sections:
            parent = section.get("parent_id")
            parent = str(parent) if parent else None
            if parent and parent not in section_by_id:
                problems.append(f"book {catalog_index}: section parent {parent} not found")
                parent = None
            children[parent].append(section)
        for values in children.values():
            values.sort(key=lambda s: (int(s.get("sort_order", 0) or 0),
                                       str(s.get("title", ""))))

        hadiths_by_section: dict[str | None, list[dict]] = collections.defaultdict(list)
        for hadith in raw_hadiths:
            sid = hadith.get("section_id")
            sid = str(sid) if sid else None
            if sid and sid not in section_by_id:
                problems.append(f"book {catalog_index}: hadith section {sid} not found")
                sid = None
            hadiths_by_section[sid].append(hadith)
        for values in hadiths_by_section.values():
            values.sort(key=lambda h: (int(h.get("sort_order", 0) or 0),
                                       str(h.get("title", ""))))

        ordered_sections: list[dict] = []
        visited: set[str] = set()

        def walk(section: dict, depth: int) -> None:
            sid = str(section.get("id"))
            if sid in visited:
                problems.append(f"book {catalog_index}: section cycle at {sid}")
                return
            visited.add(sid)
            ordered_sections.append({
                "raw": section,
                "depth": depth,
                "hadiths": hadiths_by_section.get(sid, []),
            })
            for child in children.get(sid, []):
                walk(child, depth + 1)

        for root in children.get(None, []):
            walk(root, 0)
        # Any unvisited section (e.g. disconnected) is appended in sort order.
        for section in raw_sections:
            sid = str(section.get("id"))
            if sid not in visited:
                walk(section, 0)
        loose_hadiths = hadiths_by_section.get(None, [])
        if loose_hadiths:
            loose_title = ""
            if len(loose_hadiths) == 1:
                loose_title = html_to_inline(
                    loose_hadiths[0].get("title", ""), sanitize_russian
                )
            if not loose_title:
                loose_title = "Хадисы вне разделов"
            ordered_sections.insert(0, {
                "raw": {
                    "id": None,
                    "title": loose_title,
                    "arabic_title": "",
                    "description": "",
                },
                "depth": 0,
                "hadiths": loose_hadiths,
            })
        if not ordered_sections and raw_hadiths:
            problems.append(f"book {catalog_index}: no sections reconstructed")

        book_number = catalog_index
        book_title = sanitize_russian(normalize_space(str(book_raw.get("title") or entry.get("t", ""))))
        book_arabic = sanitize_arabic(normalize_space(str(book_raw.get("arabic_title") or entry.get("a", ""))))
        book_description = html_to_inline(book_raw.get("description") or entry.get("d", ""),
                                          sanitize_russian)
        if not book_description:
            book_description = html_to_inline(entry.get("d", ""), sanitize_russian)

        book_sections: list[dict] = []
        book_hadith_number = 0
        for section_number, item in enumerate(ordered_sections, start=1):
            section_raw = item["raw"]
            section_title = sanitize_russian(normalize_space(str(section_raw.get("title", ""))))
            if not section_title:
                section_title = f"Раздел {section_number}"
            section_arabic = sanitize_arabic(normalize_space(str(section_raw.get("arabic_title", ""))))
            section_hadiths: list[dict] = []
            for hadith in item["hadiths"]:
                book_hadith_number += 1
                title = html_to_inline(hadith.get("title", ""), sanitize_russian)
                arabic_title = html_to_inline(hadith.get("arabic_title", ""), sanitize_arabic)
                description = html_to_inline(hadith.get("description", ""), sanitize_russian)
                body = html_to_paragraphs(hadith.get("body", ""), sanitize_russian)
                arabic_body = html_to_paragraphs(hadith.get("arabic_body", ""), sanitize_arabic)
                if not body and description:
                    body = [description]
                if not body:
                    problems.append(f"book {book_number} hadith {book_hadith_number}: empty russian body")
                if not arabic_body:
                    problems.append(f"book {book_number} hadith {book_hadith_number}: empty arabic body")
                for field_name, paragraphs in (("body", body), ("arabic_body", arabic_body)):
                    for p in paragraphs:
                        if TAG_RE.search(p):
                            problems.append(f"book {book_number} hadith {book_hadith_number}: HTML tag left in {field_name}: {p[:80]!r}")
                section_hadiths.append({
                    "n": book_hadith_number,
                    "title": title,
                    "arabicTitle": arabic_title,
                    "description": description,
                    "arabic": arabic_body,
                    "russian": body,
                })
            book_sections.append({
                "number": section_number,
                "title": section_title,
                "arabicTitle": section_arabic,
                "depth": int(item["depth"]),
                "hadiths": section_hadiths,
            })
            sections_meta.append({
                "book": book_number,
                "number": section_number,
                "title": section_title,
                "arabicTitle": section_arabic,
                "depth": int(item["depth"]),
                "hadithCount": len(section_hadiths),
            })
            totals["hadiths"] += len(section_hadiths)
            totals["russian_paragraphs"] += sum(len(h["russian"]) for h in section_hadiths)
            totals["arabic_paragraphs"] += sum(len(h["arabic"]) for h in section_hadiths)

        if book_hadith_number != int(entry.get("nh", book_hadith_number)):
            problems.append(
                f"book {book_number}: hadith count {book_hadith_number} != catalog {entry.get('nh')}"
            )
        if len(raw_sections) != int(entry.get("ns", len(raw_sections))):
            problems.append(
                f"book {book_number}: raw section count {len(raw_sections)} != catalog {entry.get('ns')}"
            )

        book_doc = {
            "number": book_number,
            "id": str(entry.get("id") or book_raw.get("id") or ""),
            "title": book_title,
            "arabicTitle": book_arabic,
            "description": book_description,
            "hadithCount": book_hadith_number,
            "sections": book_sections,
        }
        out_path = DATA / "books" / f"{book_number:03d}.json"
        out_path.write_text(json.dumps(book_doc, ensure_ascii=False, separators=(",", ":")),
                            encoding="utf-8")
        books_meta.append({
            "number": book_number,
            "id": book_doc["id"],
            "title": book_title,
            "arabicTitle": book_arabic,
            "description": book_description,
            "sectionCount": len(book_sections),
            "hadithCount": book_hadith_number,
        })
        stats_books.append({
            "number": book_number,
            "title": book_title,
            "rawSections": len(raw_sections),
            "readingSections": len(book_sections),
            "hadiths": book_hadith_number,
        })
        totals["books"] += 1
        totals["sections"] += len(book_sections)
        print(f"book {book_number}: {book_title}: {len(book_sections)} sections, {book_hadith_number} hadiths")

    meta_doc = {"books": books_meta, "sections": sections_meta}
    (DATA / "books.json").write_text(json.dumps(meta_doc, ensure_ascii=False, indent=1),
                                     encoding="utf-8")
    report = {
        "generated": time.strftime("%Y-%m-%d %H:%M:%S"),
        "source": "https://isnad.link/ (app.isnad.link library)",
        "totals": dict(totals),
        "books": stats_books,
        "problems": problems,
    }
    (DATA / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2),
                                      encoding="utf-8")
    print("Totals:", json.dumps(dict(totals), ensure_ascii=False))
    print("Problems:", len(problems))
    for problem in problems[:30]:
        print("  !", problem)
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
