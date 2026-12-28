"""Compile a focused probe against the current CMake production objects.

One probe:  python Data/src/world/tests/run_native_probe.py <probe.cpp or its name>
All of them: python Data/src/world/tests/run_native_probe.py --all [part of the names]
--all runs them in parallel, prints only the failures and keeps one log per
probe in Data/Build/probes/logs. --build BuildCheck uses the memory-checking
build instead (ONUA_MEMORY_CHECKS in CMakeLists.txt).
Windows frees the memory of the checked probes slowly when many run together: if
one prints its results and then does not finish in time, run it again alone.
Every probe gets what it needs from here (arguments, throw-away folders, build
variant), so the same command works for all of them.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shlex
import shutil
import subprocess
import sys

# gameplay_parameters_test includes this unit to reach its private Smart weapon selector.
REPLACES_YPABACT = {"gameplay_parameters_test"}
# Standalone probes: only these production sources, with their own flags.
STANDALONE = {
    "crashdiag_probe": ([], ["common/crashdiag.cpp.obj"]),
    "launcher_core_test": (["-std=gnu++17"], ["launcher/launcher_core.cpp"]),
}


# Parser errors open a modal dialog in the game; an unattended probe prints them instead.
QUIET_DIALOGS = """#include <SDL3/SDL.h>
#include <cstdio>
extern "C" bool SDLCALL SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags, const char *title, const char *text, SDL_Window *)
{
    std::fprintf(stderr, "DIALOG %s: %s\\n", title, text);
    return true;
}
"""
PROBE_TIMEOUT = 180


def fixtures(name, root, work):
    """Fresh throw-away folder for a probe: returns (cwd, arguments, environment)."""
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    game = root.parent
    # The game file system only takes paths relative to its working directory.
    local = work.relative_to(game).as_posix()
    cwd, args = game, []
    if name == "directory_path_test":
        (work / "OpenNeoUA.dir" / "C_").mkdir(parents=True)
        (work / "OpenNeoUA.dir" / "C_" / "inside.cfg").write_text("x\n")
        (work / "assets.directory").mkdir()
        # Folders that differ only in case: Linux keeps both, Windows only if asked to.
        (work / "Case").mkdir()
        if sys.platform == "win32":
            subprocess.run(["fsutil", "file", "setCaseSensitiveInfo", str(work / "Case"), "enable"],
                           stdout=subprocess.DEVNULL, check=False)
        for folder, entry in (("Scripts", "shipped.cfg"), ("SCRIPTS", "original.cfg")):
            (work / "Case" / folder).mkdir(exist_ok=True)
            (work / "Case" / folder / entry).write_text("x\n")
        args = [local]
    elif name == "graphic_profile_save_test":
        (work / "Data" / "Scripts").mkdir(parents=True)
        args = [local]
    elif name == "graphic_defaults_test":
        args = ["."]
    elif name == "diagnostic_startup_test":
        (work / "Data").mkdir()
        (work / "Data" / "Nucleus.ini").write_text("game.debug = no\n")
        (work / "Data" / "OpenNeoUA.ini").write_text("game.crash_diagnostics = yes\n")
        cwd = work
    (work / "probe").mkdir()
    env = {"OPENNEOUA_RANGE_TEST_DIR": local, "OPENNEOUA_PROBE_SAVE": local,
           "OPENNEOUA_PROBE_OUTPUT": local}
    return cwd, args, env


def run_all(words, jobs, build):
    """Run every probe whose name has all the words, each in its own process."""
    tests = Path(__file__).resolve().parent
    logs = tests.parents[2] / build / "probes" / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    names = [path.stem for path in sorted(tests.glob("*.cpp")) if all(word in path.stem for word in words)]

    def run(name):
        with open(logs / f"{name}.log", "w", encoding="utf-8") as log:
            return name, subprocess.run([sys.executable, __file__, name, "--build", build], stdin=subprocess.DEVNULL,
                                        stdout=log, stderr=subprocess.STDOUT).returncode

    with ThreadPoolExecutor(jobs) as pool:
        failed = [(name, code) for name, code in pool.map(run, names) if code]
    for name, code in failed:
        print(f"FAIL {name} (exit code {code}): {logs / name}.log")
        print("".join((logs / f"{name}.log").open(encoding="utf-8", errors="replace").readlines()[-8:]))
    print(f"{len(names) - len(failed)} of {len(names)} probes passed")
    return 1 if failed or not names else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", nargs="?", default="")
    parser.add_argument("probe_args", nargs="*")
    parser.add_argument("--all", action="store_true", help="run every probe in parallel")
    parser.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 2) * 3 // 5))
    parser.add_argument("--build", default="Build", help="build folder inside Data")
    args = parser.parse_args()
    if args.all or not args.source:
        return run_all([word for word in [args.source, *args.probe_args] if word], args.jobs, args.build)
    args.source = Path(args.source)
    if not args.source.is_file():
        args.source = Path(__file__).resolve().with_name(args.source.stem + ".cpp")
    root = Path(__file__).resolve().parents[3]
    build = root / args.build
    cache = dict(re.findall(r"^(\w+):\w+=(.*)$", (build / "CMakeCache.txt").read_text(encoding="utf-8"), re.M))
    ninja = Path(cache["CMAKE_MAKE_PROGRAM"])
    env = dict(os.environ)
    env["PATH"] = str(ninja.parent) + os.pathsep + env.get("PATH", "")
    commands = subprocess.check_output([str(ninja), "-C", str(build), "-t", "commands", "OpenNeoUA_Engine"], text=True, env=env).splitlines()
    compile_line = next(line for line in commands if "speech.cpp.obj" in line and " -c " in line)
    compile_args = shlex.split(compile_line.replace("\\", "/"))
    # Skip launchers (ccache) and the compiler itself: keep only its flags.
    index = next(i for i, arg in enumerate(compile_args) if arg.endswith("++.exe"))
    compiler = Path(compile_args[index])
    env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
    compile_args = compile_args[index + 1:]
    flags = compile_args[:compile_args.index("-MD")]
    output = build / "probes"
    output.mkdir(exist_ok=True)
    name = args.source.stem
    obj, executable = output / f"{name}.obj", output / f"{name}.exe"
    extra_flags, own_sources = STANDALONE.get(name, ([], None))
    subprocess.run([str(compiler), *flags, *extra_flags, "-O0", "-c", str(args.source.resolve()), "-o", str(obj)], cwd=build, env=env, check=True)
    link_line = commands[-1].replace("\\", "/")
    tail = link_line.split(compiler.as_posix(), 1)[1].lstrip('"').split(" && cd .", 1)[0]
    link_args = shlex.split(tail)
    driver = [arg for arg in link_args if arg.startswith(("--target=", "--sysroot=", "-fuse-ld="))]
    # With many objects CMake links through a response file ("@CMakeFiles/OpenNeoUA_Engine.rsp") that exists only
    # while Ninja links; its content (objects + libraries) is read from build.ninja instead.
    if any(arg.startswith("@") for arg in link_args):
        text = (build / "build.ninja").read_text(encoding="utf-8").replace("\\", "/")
        edge = next(line for line in text.splitlines() if line.startswith("build OpenNeoUA_Engine.exe:"))
        inputs = shlex.split(edge.split(":", 1)[1].split(" | ")[0])[1:]
        libs_line = next(line for line in text[text.index(edge):].splitlines() if line.strip().startswith("LINK_LIBRARIES ="))
        link_args = inputs + shlex.split(libs_line.split("=", 1)[1])
    # sdl_entry holds the platform main/WinMain: probes bring their own main.
    objects = [arg for arg in link_args if arg.endswith(".obj") and not arg.endswith("/sdl_entry.cpp.obj")
               and not (name in REPLACES_YPABACT and arg.endswith("/ypabact.cpp.obj"))]
    libraries = [arg for arg in link_args if arg.startswith(("-l", "-static-lib")) or arg.endswith(".a")]
    if own_sources is not None:
        chosen = []
        for part in own_sources:
            if part.endswith(".obj"):
                chosen += [arg for arg in objects if arg.endswith(part)]
            else:
                part_obj = output / f"{name}_{Path(part).stem}.obj"
                subprocess.run([str(compiler), *flags, *extra_flags, "-O0", "-c", str(root / "src" / part), "-o", str(part_obj)], cwd=build, env=env, check=True)
                chosen.append(str(part_obj))
        # The checked build needs its own heap and handlers in every program.
        objects = chosen + [arg for arg in objects if arg.endswith("/memcheck.cpp.obj")]
    else:
        source_text = args.source.read_text(encoding="utf-8", errors="ignore")
        if "SDL_ShowSimpleMessageBox" not in source_text:
            quiet_source, quiet_obj = output / f"{name}_quiet.cpp", output / f"{name}_quiet.obj"
            quiet_source.write_text(QUIET_DIALOGS, encoding="utf-8")
            subprocess.run([str(compiler), *flags, "-O0", "-c", str(quiet_source), "-o", str(quiet_obj)], cwd=build, env=env, check=True)
            objects.append(str(quiet_obj))
    response = output / f"{name}.rsp"
    # Probes keep whole worlds on the stack: main's frame exceeds the 2 MB default (0xC00000FD).
    stack = "-Wl,--stack,16777216"
    response.write_text("\n".join('"' + arg.replace("\\", "/") + '"' for arg in [str(obj), *objects, *libraries, stack, "-o", str(executable)]), encoding="utf-8")
    subprocess.run([str(compiler), *driver, "@" + str(response)], cwd=build, env=env, check=True)
    cwd, probe_args, probe_env = fixtures(name, root, output / "work" / name)
    env.update(probe_env)
    command = [str(executable), *(args.probe_args or probe_args)]
    if name == "crashdiag_probe":
        command = [sys.executable, str(args.source.resolve().with_name("crashdiag_test.py")), str(executable)]
    # The checked build runs several times slower.
    timeout = PROBE_TIMEOUT if args.build == "Build" else PROBE_TIMEOUT * 5
    try:
        return subprocess.run(command, cwd=cwd, env=env, timeout=timeout).returncode
    except subprocess.TimeoutExpired:
        print(f"FAIL {name} did not finish within {timeout} s")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
