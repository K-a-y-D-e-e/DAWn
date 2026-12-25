"""What the built-in planner knows about genres. Every pattern here is a common, generic groove."""

from dataclasses import dataclass, field

from .models import Mode
from .plan import Feel

X8 = "x-x-x-x-x-x-x-x-"
X16 = "xgxgxgxgxgxgxgxg"


@dataclass(frozen=True)
class Style:
    name: str
    words: tuple[str, ...]  # what a prompt calls it, in lower case
    tempo: tuple[int, int]
    swing: tuple[int, int]
    feel: Feel
    modes: tuple[Mode, ...]
    kicks: tuple[str, ...]
    snares: tuple[str, ...]
    closed_hats: tuple[str, ...]
    open_hats: tuple[str, ...]
    progressions: tuple[tuple[int, int, int, int], ...]  # scale degrees from 0, one for each bar
    bass_rhythms: tuple[str, ...] = ()  # empty: the bass follows the kick
    glide_chance: float = 0.0
    sustained: bool = True  # notes ring until the next one, as an 808 does
    melody_notes: int = 14  # in the four bars of a verse
    melody_on_eighths: bool = True
    drummer_style: str | None = None  # what the drum model calls it, if it has learned it
    titles: tuple[str, ...] = field(default=("Night Drive", "Low Light", "City Glass", "After Hours"))


MINOR_MOVES = ((0, 0, 5, 4), (0, 0, 3, 4), (0, 5, 2, 6), (0, 0, 0, 6), (0, 3, 5, 4))
DARK_MOVES = ((0, 0, 1, 0), (0, 0, 5, 4), (0, 1, 0, 6), (0, 0, 0, 1))
SOUL_MOVES = ((0, 3, 4, 3), (1, 4, 0, 5), (0, 5, 1, 4), (3, 2, 1, 0))

STYLES: tuple[Style, ...] = (
    Style(
        name="Trap",
        words=("trap", "808", "atlanta", "rage", "plugg"),
        tempo=(134, 150),
        swing=(50, 54),
        feel="natural",
        modes=("minor", "minor", "phrygian"),
        kicks=("X-----x---x-----", "X--x------x--x--", "X------x--x-----", "X-x-------x---x-"),
        snares=("--------X-------",),
        closed_hats=(X8, "x-x-x-xxx-x-x-x-", "x-xxx-x-x-xxx-x-", "x-x-xxx-x-x-x-xx"),
        open_hats=("----------------", "--------------x-", "------x---------"),
        drummer_style="trap",
        progressions=MINOR_MOVES,
        glide_chance=0.22,
        titles=("Cold Chrome", "Midnight Toll", "Steel Garden", "Velvet Alarm"),
    ),
    Style(
        name="Drill",
        words=("drill", "uk drill", "ny drill", "brooklyn"),
        tempo=(138, 146),
        swing=(50, 53),
        feel="natural",
        modes=("minor", "phrygian"),
        kicks=("X-----x---x-----", "X--x------x-----", "X-----x------x--"),
        snares=("------x-------X-", "------X-------x-"),
        closed_hats=("x--x--x-x--x--x-", "x--x--xxx--x--x-", "x--x--x--x--x-x-"),
        open_hats=("----------------", "----------x-----"),
        progressions=DARK_MOVES,
        glide_chance=0.5,
        titles=("Grey Estate", "Last Bus North", "Static Rain", "Cold Stairwell"),
    ),
    Style(
        name="Boom Bap",
        words=("boom bap", "boombap", "old school", "90s", "east coast", "golden era", "hip hop", "hip-hop"),
        tempo=(84, 96),
        swing=(57, 63),
        feel="laid_back",
        modes=("minor", "dorian"),
        kicks=("X------x--x-----", "X-x-------x--x--", "X--x---x--x-----"),
        snares=("----X-------X---", "----X--g----X---", "----X-------X--g"),
        closed_hats=(X8, "x-x-x-xgx-x-x-xg"),
        open_hats=("----------------", "--------------x-"),
        drummer_style="hiphop",
        progressions=SOUL_MOVES,
        titles=("Corner Store", "Dusty Needle", "Brick and Vinyl", "Uptown Steam"),
    ),
    Style(
        name="Lo-fi",
        words=("lofi", "lo-fi", "lo fi", "chill", "study", "relaxed", "jazzy"),
        tempo=(72, 86),
        swing=(58, 64),
        feel="laid_back",
        modes=("dorian", "minor", "major"),
        kicks=("X-----x---x-----", "X------x--x-----", "X---------x-----"),
        snares=("----x-------x---", "----x-------x--g"),
        closed_hats=(X8, "x-g-x-g-x-g-x-g-"),
        open_hats=("----------------",),
        drummer_style="hiphop",
        progressions=SOUL_MOVES,
        titles=("Window Seat", "Slow Kettle", "Paper Lamp", "Sunday Rain"),
    ),
    Style(
        name="House",
        words=("house", "deep house", "tech house", "disco", "four on the floor", "club"),
        tempo=(120, 127),
        swing=(50, 56),
        feel="tight",
        modes=("minor", "dorian"),
        kicks=("X---X---X---X---",),
        snares=("----X-------X---",),
        closed_hats=(X16, "g-x-g-x-g-x-g-x-", "x-xgx-xgx-xgx-xg"),
        open_hats=("--x---x---x---x-",),
        progressions=((0, 0, 3, 4), (0, 5, 3, 4), (0, 0, 5, 6)),
        bass_rhythms=("--x---x---x---x-", "--x--xx---x--xx-", "x--x--x---x--x--"),
        sustained=False,
        titles=("Mirror Floor", "Warehouse Sun", "Glass Elevator", "Four Till Late"),
    ),
    Style(
        name="Afrobeats",
        words=("afrobeat", "afrobeats", "afro", "amapiano", "afropop"),
        tempo=(98, 112),
        swing=(52, 57),
        feel="natural",
        modes=("minor", "major", "dorian"),
        kicks=("X--x--x---x--x--", "X-----x-X-----x-", "X--x----X--x----"),
        snares=("---x--x----x--x-", "------x-----x---", "---x--x---x-x---"),
        closed_hats=("x-xgx-xgx-xgx-xg", X8),
        open_hats=("----------------", "--x-------x-----"),
        progressions=((0, 3, 4, 3), (0, 5, 3, 4), (3, 4, 0, 0)),
        bass_rhythms=("x--x--x---x-x---", "x-----x-x--x----", "x--x----x--x--x-"),
        titles=("Lagos Evening", "Palm Shade", "Golden Coast", "Warm Asphalt"),
    ),
    Style(
        name="R&B",
        words=("r&b", "rnb", "r and b", "soul", "smooth", "romantic", "love"),
        tempo=(66, 92),
        swing=(54, 60),
        feel="laid_back",
        modes=("minor", "major", "dorian"),
        kicks=("X------x--x-----", "X--x------x-----", "X-----xx--------"),
        snares=("----x-------x---", "--------X-------"),
        closed_hats=(X8, "x-xgx-x-x-xgx-xx"),
        open_hats=("----------------", "--------------x-"),
        drummer_style="soul",
        progressions=SOUL_MOVES,
        glide_chance=0.12,
        titles=("Silk Hour", "Closer Still", "Amber Room", "Slow Orbit"),
    ),
    Style(
        name="Reggaeton",
        words=("reggaeton", "dembow", "latin", "perreo"),
        tempo=(88, 100),
        swing=(50, 52),
        feel="tight",
        modes=("minor",),
        kicks=("X---X---X---X---",),
        snares=("---x--x----x--x-",),
        closed_hats=(X8, "----------------"),
        open_hats=("----------------", "--x-------x-----"),
        progressions=((0, 5, 2, 6), (0, 3, 5, 4), (0, 0, 5, 4)),
        bass_rhythms=("x--x--x-x--x--x-", "x-----x-x-----x-"),
        titles=("Calle Ocho Rain", "Neon Mango", "Red Balcony", "Late Tide"),
    ),
    Style(
        name="Drum & Bass",
        words=("drum and bass", "drum & bass", "dnb", "d&b", "jungle", "breakbeat"),
        tempo=(170, 176),
        swing=(50, 53),
        feel="tight",
        modes=("minor", "phrygian"),
        kicks=("X---------x-----", "X-x-------x-----"),
        snares=("----X-------X---", "----X--g-g--X---"),
        closed_hats=(X8, "x-xgx-xgx-xgx-xg"),
        open_hats=("----------------", "------x---------"),
        progressions=DARK_MOVES,
        bass_rhythms=("x-----x---x-----", "x--x----x-----x-"),
        titles=("Undertow", "Night Runner", "Tunnel Vision", "Signal Lost"),
    ),
    Style(
        name="Phonk",
        words=("phonk", "memphis", "drift"),
        tempo=(130, 145),
        swing=(50, 54),
        feel="tight",
        modes=("phrygian", "minor"),
        kicks=("X--x--x-X--x--x-", "X-----x-X-x-----"),
        snares=("----X-------X---",),
        closed_hats=(X8, X16),
        open_hats=("--x---x---x---x-", "----------------"),
        progressions=DARK_MOVES,
        glide_chance=0.25,
        titles=("Tyre Smoke", "Red Line", "Ghost Lane", "Chrome Teeth"),
    ),
)
