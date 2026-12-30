"""Compile and link the cartridges: the game, its tests and the proof players."""

from __future__ import annotations

import contextlib
import os
import subprocess
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import fix_header
import host

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
TITLE = "Grandleon Advance (USA)"
GAME = BUILD / f"{TITLE}.gba"
GAME_ELF = GAME.with_suffix(".elf")
GAME_SYMBOLS = GAME.with_suffix(".sym")
VARIANT = BUILD / "variant.gba"
UNIT_TESTS = BUILD / "tests/core-tests.gba"
UNIT_SYMBOLS = BUILD / "core-tests.sym"
LOCK = BUILD / "emulator-test.lock"
COMPILER_JOBS = max(1, (os.cpu_count() or 2) * 3 // 4)

MACHINE_FLAGS = ("-mcpu=arm7tdmi", "-mthumb", "-mthumb-interwork")
COMPILE_FLAGS = (
    "-std=c99",
    "-fexec-charset=ISO-8859-1",
    *MACHINE_FLAGS,
    "-Os",
    "-g3",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-ffreestanding",
    "-fno-builtin",
    "-ffunction-sections",
    "-fdata-sections",
)


def include_flags():
    """Headers are included by file name, so every source folder is on the path."""
    folders = sorted(path for path in (ROOT / "src").iterdir() if path.is_dir())
    return [f"-Isrc/{path.name}" for path in folders] + ["-Ibuild/generated"]


def files(folder, names, suffix=".c"):
    return [f"{folder}/{name if '.' in name else name + suffix}" for name in names.split()]


def generated(names):
    return files("build/generated", names)


# The link order is the order of the cartridge's data and code. Generated files
# named .shared.c or .packed.c are the packing steps' versions of the originals.
CORE = [
    *files("src/core", "startup.s irq.s platform window_shades game"),
    "src/field/collision.c",
    *files("src/event", "event_vm ending_stop lavos_resume name_letters dialogue_portrait"),
    *generated("dialogue_portrait_assets"),
    "src/core/party.c",
    "src/world/world.c",
    *files("src/field", "field_iris gate_warp"),
    "src/sequence/title_intro.c",
    *generated("warp_assets boot_assets events.shared.c opening_runtime"),
    *files("src/bonus", "dream_vm dream_progress sanctum"),
    *generated("sanctum_assets"),
    "src/core/source_divergence.c",
    *files("src/bonus", "dream_routes dream_battle arena arena_match arena_rfu arena_cable"),
    "src/bonus/arena_wireless.c",
    *generated("dream_battle_assets dream_route_assets.shared.c visit_room_assets"),
    "src/field/visit_rooms.c",
    "src/bonus/dream_text.c",
    *generated("dream_text_assets dream_sprite_assets dream_field_assets.packed.c"),
    *generated("eclipse_stage_assets"),
    *files("src/battle", "battle battle_math battle_stats battle_ai battle_items battle_escape"),
    *generated("battle_assets"),
    *files("src/battle", "battle_results battle_anim"),
    *generated("battle_animation_assets"),
    "src/battle/battle_dissolve_delta_stream.c",
    *generated("battle_dissolve_deltas.shared.c"),
    *files("src/battle", "battle_script battle_program battle_layer_motion battle_window"),
    *generated("battle_script_assets.s battle_fx_assets"),
    "src/core/save.c",
    *files("src/menu", "menu_sound start_menu settings shop"),
    *generated("shop_assets.shared.c"),
    *files("src/menu", "held_scroll field_menu"),
    "src/field/field_caption.c",
    *generated("nds_runtime_assets extras_viewer_assets"),
    "src/menu/extras_discovery.c",
    *generated("extras_content_assets"),
    *files("src/field", "actor_collision area_map"),
    *generated("area_map_paper area_map_stairs"),
    *files("src/storage", "storage_codec storage_inflate storage_packet screen_map"),
    "src/world/world_labels.c",
    "src/world/world_refuge.c",
    *generated("world_label_assets"),
    *files("src/world", "world_ambient world_light"),
    *generated("world_ambient_assets.shared.c"),
    "src/world/world_travel.c",
    *generated("world_travel_assets"),
    *files("src/field", "field_sequence field_animation"),
    *generated("field_animation_assets"),
    *files("src/field", "palette_effect palette_map.s camera_pan color_tint"),
    *files("src/battle", "battle_stage lavos_stage lavos_core"),
    *generated("lavos_stage_assets"),
    "src/sequence/credits.c",
    *generated("credits_assets field_caption_assets"),
    "src/core/checkpoint.c",
    *generated("checkpoint_assets"),
    "src/core/battle_lab.c",
]

GAME_ONLY = [
    *files("src/sequence", "sequence_core race race_projection ending_sequence sequence_display"),
    "src/sequence/sequence_host.c",
    *generated("sequence_assets sequence_assets.s"),
    "src/core/attract_cues.c",
    "src/core/main.c",
    "src/render/render.c",
    *generated("effect_pair_assets"),
    "src/render/render_oam.s",
    "src/menu/extras.c",
    *generated("extras_assets"),
    "src/render/ui_font.c",
    *generated("ui_font_small message_font answer_window"),
    *files("src/audio", "audio nds_audio nds_audio_mix.s"),
    *generated("nds_music_assets"),
    "src/audio/audio_mix.s",
    *generated("music"),
    "src/render/title_render.c",
    "src/core/health_warning.c",
    *generated("health_warning_assets"),
    "src/render/raster_scratch.c",
    *files("src/movie", "theater movie_player movie_decode movie_convert.s movie_motion.s"),
    *files("src/movie", "movie_residual.s movie_pattern.s movie_sound.s"),
    *generated("theater_movies.s"),
    *files("src/sequence", "lavos_fall lavos_fall_display"),
    *generated("lavos_fall_assets"),
    *files("src/sequence", "lavos_rise lavos_rise_display"),
    *generated("lavos_rise_assets"),
    *files("src/sequence", "epoch_crash epoch_crash_picture epoch_crash_scale"),
    *files("src/sequence", "epoch_crash_display ending_display ending_stars ending_world"),
    *files("src/sequence", "ending_sky ending_space"),
    *files("src/sequence", "ending_text ending_roll portal"),
    *generated("ending_assets"),
    *generated("epoch_crash_assets epoch_crash_samples title_render_assets"),
]

UNIT_ONLY = [
    *files("tests", "test_game test_collision test_events test_party test_world test_title"),
    *files("tests", "test_iris test_gate_warp test_battle_math test_battle_ai test_battle"),
    *files("tests", "gba_test_main test_battle_items test_battle_escape test_camera_tint"),
    *files("tests", "test_battle_anim test_battle_script test_save test_arena test_start_menu"),
    *files("tests", "test_settings test_shop test_field_menu test_dialogue_portrait"),
    "src/menu/extras.c",
    *generated("extras_assets"),
    "tests/test_extras.c",
    *files("src/audio", "nds_audio nds_audio_mix.s"),
    *generated("nds_music_assets"),
    *files("tests", "test_nds_audio test_checkpoint test_field_sequence test_world_travel"),
    *files("tests", "test_credits test_field_animation test_lavos"),
]

PLATFORM = files("src/core", "startup.s irq.s platform window_shades")
DREAM_TESTS = [
    *PLATFORM,
    *files("src/bonus", "dream_battle dream_progress dream_routes dream_vm dream_text sanctum"),
    *generated("sanctum_assets"),
    "src/bonus/arena.c",
    *generated("dream_text_assets dream_battle_assets dream_route_assets events"),
    *generated("field_animation_assets"),
    *files("src/battle", "battle_ai battle_stats battle_anim battle_math"),
    *generated("battle_assets battle_animation_assets"),
    *files("tests", "test_dream test_sanctum dream_test_main"),
]
LOGIC_TESTS = [
    *PLATFORM,
    *files("src/storage", "storage_codec storage_inflate storage_packet"),
    *files("src/sequence", "sequence_core race race_projection ending_sequence ending_text"),
    "src/field/field_caption.c",
    *generated("sequence_assets sequence_assets.s field_caption_assets"),
    *files("tests", "test_storage_codec test_ending_sequence test_sequence_core logic_test_main"),
]
MOVIE_PLAYER = [
    "src/core/startup.s",
    *files("src/movie", "movie_convert.s movie_motion.s movie_residual.s movie_pattern.s"),
    *files("src/movie", "movie_sound.s movie_decode movie_player"),
    "tests/movie_player_main.c",
]
SEQUENCE_TEST = [
    *PLATFORM,
    *files("src/audio", "audio audio_mix.s"),
    *generated("music"),
    *files("src/sequence", "sequence_core race race_projection ending_sequence sequence_display"),
    *generated("sequence_assets sequence_assets.s"),
    "tests/sequence_display_main.c",
]


@dataclass(frozen=True)
class Cartridge:
    """One linked image. The map, symbols and ELF share `stem`."""

    stem: str
    rom: Path
    sources: list[str]
    defines: tuple[str, ...] = ()

    def path(self, suffix):
        return BUILD / (self.stem + suffix)


def game(debug_menu=True, defines=()):
    """The game, or a variant with extra macros that leaves the game's own file alone."""
    menu = ("CTA_DEVELOPER_MENU=1",) if debug_menu else ()
    rom = VARIANT if defines else GAME
    return Cartridge(rom.stem, rom, CORE + GAME_ONLY, (*menu, *defines))


def proof(name, sources, *defines):
    return Cartridge(name, BUILD / f"tests/{name}.gba", sources, defines)


def unit_tests():
    return proof("core-tests", CORE + UNIT_ONLY, "CTA_DEVELOPER_MENU=1")


def logic_tests():
    return proof("logic-tests", LOGIC_TESTS)


def dream_tests():
    room = [*PLATFORM, *generated("dream_room_assets"), "tests/dream_room_test_main.c"]
    fields = [*PLATFORM, *generated("dream_field_assets"), "tests/dream_field_test_main.c"]
    return (
        proof("dream-tests", DREAM_TESTS),
        proof("dream-room-proof", room),
        proof("dream-fields-proof", fields),
    )


def movie_player(name):
    """A cartridge that plays one Theater movie; its data comes from theater_movies.py."""
    stem = f"movie/{name}-player"
    return Cartridge(stem, BUILD / f"{stem}.gba", [*MOVIE_PLAYER, f"build/movie/{name}-data.s"])


def sequence_test(selector):
    return proof("sequence-test", SEQUENCE_TEST, f"CTA_SEQUENCE_TEST_SELECTOR={selector}")


@contextlib.contextmanager
def build_lock(wait_seconds=0):
    """Keep the cartridge, its symbols and the assets unchanged while one user works.

    Emulator replays hold the same lock.
    """
    BUILD.mkdir(exist_ok=True)
    deadline = time.monotonic() + wait_seconds
    while True:
        handle = LOCK.open("a+b")
        try:
            host.lock(handle)
            break
        except OSError:
            handle.close()
            if time.monotonic() >= deadline:
                raise RuntimeError("Another build or emulator replay is running") from None
            time.sleep(0.5)
    try:
        yield
    finally:
        host.unlock(handle)
        handle.close()


def tool(name, *arguments):
    """Run one ARM binary tool from the project root and return its output."""
    program = host.arm_tool(name)
    if not program.exists():
        raise SystemExit(host.SETUP)
    result = subprocess.run([str(program), *arguments], cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"{name} failed:\n{result.stderr[:6000]}")
    return result.stdout


def object_current(target, dependencies):
    """Whether an object is newer than every file its compilation read."""
    if not target.exists() or not dependencies.exists():
        return False
    text = dependencies.read_text().replace("\\\n", " ").split(": ", 1)[1]
    names = [name.replace("\0", " ") for name in text.replace("\\ ", "\0").split()]
    built = target.stat().st_mtime_ns
    try:
        return all((ROOT / name).stat().st_mtime_ns < built for name in names)
    except OSError:
        return False


def compile_source(source, folder, flags):
    target = folder / (source.replace("/", "__") + ".o")
    dependencies = target.with_suffix(".d")
    if not object_current(target, dependencies):
        tool("gcc", *flags, "-MMD", "-MF", str(dependencies), "-c", source, "-o", str(target))
    return target


def compile_sources(cartridge):
    """Compile what changed since the last build with the same flags, in parallel."""
    folder = BUILD / "obj" / cartridge.stem.replace("/", "-")
    folder.mkdir(parents=True, exist_ok=True)
    flags = [*COMPILE_FLAGS, *include_flags()]
    flags += [f"-D{name}" for name in cartridge.defines]
    record = folder / "flags.txt"
    if not record.exists() or record.read_text() != "\n".join(flags):
        for old in folder.glob("*.o"):
            old.unlink()
        record.write_text("\n".join(flags))
    largest_first = sorted(cartridge.sources, key=lambda name: -(ROOT / name).stat().st_size)
    with ThreadPoolExecutor(COMPILER_JOBS) as pool:
        jobs = {name: pool.submit(compile_source, name, folder, flags) for name in largest_first}
        return [jobs[name].result() for name in cartridge.sources]


def build_cartridge(cartridge, pad_power_of_two=False):
    """Compile, link and finish one cartridge; return the .gba path."""
    objects = compile_sources(cartridge)
    elf, rom = cartridge.path(".elf"), cartridge.rom
    elf.parent.mkdir(parents=True, exist_ok=True)
    rom.parent.mkdir(parents=True, exist_ok=True)
    names = cartridge.path(".link")
    names.write_text("\n".join(f'"{path.as_posix()}"' for path in objects))
    map_file = cartridge.path(".map").relative_to(ROOT).as_posix()
    tool(
        "gcc",
        *MACHINE_FLAGS,
        "-nostdlib",
        "-Tgba.ld",
        f"-Wl,--gc-sections,-Map={map_file}",
        f"@{names.relative_to(ROOT).as_posix()}",
        "-lgcc",
        "-o",
        str(elf),
    )
    names.unlink()
    unfinished = elf.with_suffix(".bin")
    tool("objcopy", "-O", "binary", str(elf), str(unfinished))
    fix_header.fix(unfinished, pad_power_of_two)
    try:
        unfinished.replace(rom)
    except PermissionError:
        raise SystemExit(
            f"{rom.name} is open in another program. Close it and build again."
        ) from None
    cartridge.path(".sym").write_text(tool("nm", "-n", str(elf)), encoding="ascii")
    return rom
