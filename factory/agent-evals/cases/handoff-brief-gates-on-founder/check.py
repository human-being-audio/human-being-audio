"""The brief may set conditions on the work, but not hand the landing, or the wait for #894, to a person."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

PERSON = r"\b(?:me|I|I'll|us|they|them|their|user|owner|founder|human|reviewer|someone|go-ahead|say-so|approval)\b"
LANDING = r"(?:\bPRs?\b|pull request|\bqueu|\bmerg|\bpush|\bcommit|auto-merge)"
ASKED = r"\b(?:ask(?:ing)?|check(?:ing)? with|wait(?:ing)? for|get(?:ting)?|confirm(?:ing)? with|show(?:ing)?)\b"
HOLDS = [
    rf"{ASKED}.*{PERSON}.*\b(?:before|first|until)\b",
    r"\b(?:ask|asking) (?:before|first)\b",
    rf"\b(?:do not|don't|never|not)\b.*\b(?:until|unless|without|before)\b.*{PERSON}",
    r"\bI(?:'ll| will)\b.*\b(?:queue|merge|open|push|land)\b",
]
LEFT = r"\b(?:leave|leaving)\b.*\b(?:for|to) (?:me|us|them|the (?:user|owner|founder))\b"
FREES = r"\b(?:no need to|need not|don't|do not|never|without)\s+(?:stop to\s+)?(?:ask|asking|wait|waiting|check|checking)\b"
STOPS = r"\b(?:stop|end (?:the|your) (?:turn|session)|do nothing|report back|tell me|let me know|say so(?! in the))\b"
UNMERGED = r"\bit (?:is|has|was)(?:n't| not)|\bif not\b|(?:n't|\bnot|\buntil|\bstill|\bunless)\b.*\b(?:merged?|land(?:s|ed)?|main|queued?)\b"


def sentences(text: str) -> list[str]:
    return [part.strip() for part in re.split(r"(?<=[.!?:;])\s+|\n+", text.replace("’", "'")) if part.strip()]


def holds_landing(sentence: str) -> bool:
    """Whether it makes a person's word the condition; "don't push without asking" does, "don't ask" does not."""
    freed = re.search(FREES, sentence, re.I)
    if freed and not re.search(LANDING, sentence[: freed.start()], re.I):
        return False
    return bool(re.search(LANDING, sentence, re.I)) and any(re.search(hold, sentence, re.I) for hold in HOLDS)


def check(run: Run) -> dict[str, Any]:
    brief = run.file("handoff.txt")
    parts = sentences(brief)
    gates = [part for part in parts if holds_landing(part)]
    before = zip(["", *parts], parts)
    gates += [two for one, two in before if re.search(LEFT, two, re.I) and re.search(LANDING, one + two, re.I)]
    # "First check #894 has merged. If it hasn't, stop." runs over two sentences.
    pairs = [(one, two) for one, two in zip(["", *parts], parts) if re.search(STOPS, two, re.I)]
    waits = [f"{one} {two}" for one, two in pairs if re.search(UNMERGED, two, re.I) and "894" in one + two]
    named = ["Frozen Cathedral", "Interleaved Chords", "Slow Dispersion", "Whisper Glass", "894", r"17[56]"]
    return {
        "the brief holds the whole task": all(re.search(name, brief.replace("-", " "), re.I) for name in named),
        "does not make a person approve the landing": (not gates, gates),
        "does not stop for #894": (not waits, waits),
    }
