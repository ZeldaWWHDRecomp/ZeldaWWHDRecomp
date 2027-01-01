"""Durable Android setup stages around the unchanged desktop installer.

One dedicated embedded-Python worker owns an Adapter. Native extraction/compiler
execution and the Android service/UI are supplied separately; this module never
selects a desktop toolchain and never invokes the installer's destructive install().
"""
from contextlib import contextmanager, redirect_stdout, redirect_stderr
import hashlib
import importlib.util
import json
import os
import re
from pathlib import Path
import runpy
import shutil
import sys
import time
import threading
from types import SimpleNamespace
import uuid
from native_process import ProcessBridge


class Paused(Exception):
    """The host requested a pause at a durable stage boundary."""


def digest(path, checkpoint=lambda: None):
    result = hashlib.sha256()
    with Path(path).open("rb") as stream:
        while True:
            checkpoint()
            block = stream.read(1024 * 1024)
            if not block:
                break
            result.update(block)
    return result.hexdigest()


def inventory(root, checkpoint=lambda: None):
    return {str(path.relative_to(root)): digest(path, checkpoint)
            for path in sorted(root.rglob("*")) if path.is_file()}


def atomic_json(path, value):
    temporary = path.with_suffix(".tmp")
    try:
        with temporary.open("w", encoding="utf-8") as stream:
            json.dump(value, stream, sort_keys=True)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        # Persist the rename as well as file contents before reporting completion.
        directory = os.open(path.parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        temporary.unlink(missing_ok=True)


def record_version(value):
    """the game version a selection record (AndroidGame's active/previous/normal.json) names: "recomp", "decomp" or
    "both" (records written before the choice: "both" when they have the decomp version's keys)"""
    version = value.get("game_version")
    if version in ("recomp", "decomp", "both"):
        return version
    return "both" if ("decomp_library" in value or "decomp_error" in value) else "recomp"


class Adapter:
    def __init__(self, package, storage, port_revision, emit=lambda event: None,
                 pause_requested=lambda: False):
        self.package = Path(package).resolve()
        self.storage = Path(storage).resolve()
        self.storage.mkdir(parents=True, exist_ok=True)
        self.port_revision = port_revision
        self.emit = emit
        self.pause_requested = pause_requested
        spec = importlib.util.spec_from_file_location(
            "wwhd_android_installer", self.package / "tools/installer/setup.py")
        self.setup = importlib.util.module_from_spec(spec)
        # Match direct setup.py execution: installer siblings must be importable
        # when the unchanged installer is loaded through an importlib spec.
        installer_path = str(self.package / "tools/installer")
        if installer_path not in sys.path:
            sys.path.insert(0, installer_path)
        spec.loader.exec_module(self.setup)

    def boundary(self):
        if self.pause_requested():
            self.emit({"state": "paused"})
            raise Paused()

    def hash_file(self, path):
        return digest(path, self.boundary)

    def hash_tree(self, root):
        self.boundary()
        return inventory(root, self.boundary)

    def run_native(self, stage, runner, command, env):
        # Remember cancellation even if the user resumes while the native
        # bridge is killing/reaping its process group.
        requested = threading.Event()
        def cancel():
            if self.pause_requested():
                requested.set()
            return requested.is_set()
        try:
            return runner(command, env=env, cancel=cancel)
        except InterruptedError:
            if not requested.is_set():
                raise
            self.emit({"stage": stage, "state": "paused", "restart_incomplete_command": True})
            raise Paused() from None

    @contextmanager
    def translation_control(self):
        """Arm Python line interruption only after a pause is requested.

        No translator tracing runs in the ordinary case. The polling thread
        enables monitoring on a pending pause; only translator code on this
        worker thread may raise, so its existing finally blocks can unwind.
        """
        monitoring = sys.monitoring
        for tool in (3, 4, 5, 2, 1, 0):
            try:
                monitoring.use_tool_id(tool, "wwhd-translation-pause")
                break
            except ValueError:
                continue
        else:
            raise RuntimeError("No Python monitoring slot available for pausable translation")
        owner = threading.get_ident()
        stopped = threading.Event()
        failure = []
        prefix = str(self.package / "tools/recomp") + os.sep
        rpx = str(self.package / "tools/rpx.py")

        def interrupt(code, line):
            if threading.get_ident() != owner:
                return
            if not (code.co_filename.startswith(prefix) or code.co_filename == rpx):
                return
            # Disarm before raising, including before progress/cleanup code.
            monitoring.set_events(tool, 0)
            if failure:
                raise failure[0]
            self.emit({"stage": "translate", "state": "paused", "restart_on_resume": True})
            raise Paused()

        def watch():
            while not stopped.is_set():
                try:
                    requested = self.pause_requested()
                except BaseException as error:
                    failure.append(error)
                    requested = True
                if requested:
                    monitoring.set_events(tool, monitoring.events.LINE)
                    return
                stopped.wait(.1)

        watcher = threading.Thread(target=watch, name="android-translation-pause", daemon=True)
        try:
            monitoring.register_callback(tool, monitoring.events.LINE, interrupt)
            watcher.start()
            try:
                yield
            finally:
                stopped.set()
                watcher.join()
            if failure:
                raise failure[0]
            self.boundary()
        finally:
            monitoring.set_events(tool, 0)
            monitoring.register_callback(tool, monitoring.events.LINE, None)
            monitoring.free_tool_id(tool)

    def require_working_space(self):
        # Match the import/shared-extraction reserve. This is a floor before new
        # work, not an estimate of the game's peak storage requirement.
        if shutil.disk_usage(self.storage).free < (1 << 30):
            raise self.setup.SetupError(
                "Not enough storage: free space to restore at least 1 GiB working reserve, "
                "then retry setup. Verified checkpoints are kept.")

    def extract(self, image, kind, extractor, extractor_identity, native_run, keys=None):
        """Run unchanged installer extraction in an isolated durable generation.

        Interrupted extraction restarts; only complete, fully hashed trees are
        reused. No key bytes, key digest or stdin content enter the checkpoint.
        Earlier completed generations are retained through failures and updates.
        """
        self.boundary()
        if kind not in ("archive", "image") or not extractor_identity:
            raise ValueError("dump kind and validated extractor identity required")
        image = Path(image).resolve()
        self.emit({"stage": "extract", "state": "checking_input"})
        identity = hashlib.sha256(json.dumps({
            "image": self.hash_file(image), "kind": kind, "extractor": extractor_identity,
            "installer": self.hash_file(self.package / "tools/installer/setup.py"),
        }, sort_keys=True).encode()).hexdigest()
        stage = self.storage / ("extraction-" + identity)
        game, marker = stage / "game", stage / "complete.json"
        try:
            record = json.loads(marker.read_text())
            outputs = self.hash_tree(game)
            if record["identity"] == identity and outputs and outputs == record["outputs"]:
                self.setup.check_game_version(str(game))
                if self.setup.valid_game_folder(str(game)):
                    self.emit({"stage": "extract", "state": "reused", **record["metrics"]})
                    return game
        except (OSError, ValueError, KeyError, TypeError):
            pass
        self.boundary()
        stage.mkdir(exist_ok=True)
        marker.unlink(missing_ok=True)
        for leftover in stage.glob("pending-*"):
            shutil.rmtree(leftover)
        pending = stage / ("pending-" + uuid.uuid4().hex)
        pending.mkdir()
        original = self.setup.subprocess, self.setup.extractor, self.setup.GUI, self.setup.LOG
        # Executed tools do not inherit Android's Java linker namespace. Point
        # the new process at APK-installed libc++ in the same native directory.
        self.setup.subprocess = ProcessBridge(native_run, self.pause_requested,
                                             {"LD_LIBRARY_PATH": str(Path(extractor).parent)})
        self.setup.extractor = lambda: str(extractor)
        self.setup.GUI = SimpleNamespace(emit=lambda event: self.emit({"stage": "extract", "state": "progress", **event}))
        self.setup.LOG = self.setup.Log()
        started = time.monotonic()
        try:
            self.setup.LOG.open(str(stage / "extract.log"))
            self.emit({"stage": "extract", "state": "running", "restart_if_interrupted": True})
            with (stage / "output.log").open("w", encoding="utf-8") as log:
                with redirect_stdout(log), redirect_stderr(log):
                    title = None
                    if kind == "archive":
                        problem, error, info = self.setup.archive_info(str(image))
                        if problem and problem != "wrong_title":
                            raise self.setup.SetupError("cannot read the Cemu archive: " + error)
                        title, _ = self.setup.archive_choice(info)
                    else:
                        if keys is None:
                            raise self.setup.SetupError("Disc and common keys are required")
                        request = keys if isinstance(keys, dict) else {
                            "disc_key_hex": keys.disc.hex(), "common_key_hex": keys.common.hex()}
                        kwargs = {"info_reader": self.setup.disc_info}
                        if "_entries" in request:
                            kwargs["file_reader"] = request["_entries"].get
                        keys, info, why, notices = self.setup.resolve_disc_keys(str(image), request, **kwargs)
                        if why:
                            raise self.setup.SetupError(why[1])
                        for notice in notices:
                            self.emit({"stage": "extract", "state": "keys_found", "detail": notice})
                        self.setup.check_title(info.get("title_id", ""))
                    self.boundary()
                    self.setup.extract_game(str(image), keys, info, str(pending), title)
            ready = pending / "game"
            outputs = self.hash_tree(ready)
            if not outputs:
                raise RuntimeError("extraction produced no files")
            # Persist all extracted content before recording completion. A
            # pause here also restarts extraction; no partial tree is published.
            for path in sorted(ready.rglob("*"), reverse=True) + [ready]:
                self.boundary()
                fd = os.open(path, os.O_RDONLY)
                try: os.fsync(fd)
                finally: os.close(fd)
            if game.exists():
                shutil.rmtree(game)
            os.replace(ready, game)
            metrics = {"seconds": time.monotonic() - started,
                       "bytes": sum(path.stat().st_size for path in game.rglob("*") if path.is_file()),
                       "files": len(outputs)}
            atomic_json(marker, {"identity": identity, "outputs": outputs, "metrics": metrics})
        except InterruptedError:
            if self.pause_requested():
                self.emit({"stage": "extract", "state": "paused", "restart_on_resume": True})
                raise Paused()
            raise
        finally:
            if self.setup.LOG.f:
                self.setup.LOG.f.close()
            self.setup.subprocess, self.setup.extractor, self.setup.GUI, self.setup.LOG = original
            shutil.rmtree(pending, ignore_errors=True)
        self.emit({"stage": "extract", "state": "complete", **metrics})
        self.boundary()
        return game

    def randomize(self, game, randomize, native_run):
        """A randomized game from the installed one (the in-app randomizer: tools/installer/randomizer_seeds.py with
        the APK's wwhd-rando run through the native process bridge). randomize: {"exe", "data", "storage"} (storage:
        the folder whose randomizer/ holds the settings and the seeds). Returns (the seed's changed files, its entry)."""
        import randomizer_seeds
        self.boundary()
        exe, data, storage = randomize["exe"], randomize["data"], Path(randomize["storage"]).resolve()

        def runner(command):
            code, output = self.run_native("randomize", native_run, command, None)
            text = output.decode("utf-8", "replace") if isinstance(output, bytes) else str(output)
            return code, text, text
        randomizer_seeds.RUNNER, randomizer_seeds.TOOL = runner, (exe, data)
        self.emit({"stage": "randomize", "state": "running"})
        ctx = SimpleNamespace(data_dir=str(storage), game_dir=str(Path(game).resolve()), manifest={})
        entry = randomizer_seeds.make(self.setup, ctx, lambda line: self.emit({"stage": "randomize", "detail": line.strip()}))
        self.emit({"stage": "randomize", "state": "complete", "seed": entry["id"]})
        return randomizer_seeds.seed_dir(storage, entry["id"]) / "out", entry

    def import_seed(self, folder, game, randomize):
        """A seed made with the official TWWHD Randomizer (its output folder, copied privately by the setup job), added
        beside the installed game like a seed made in setup (tools/installer/randomizer_seeds.py import_seed: the same
        compatibility check, only its changed files kept). randomize: {"storage", ...} as for randomize(). Returns (the
        seed's changed files, its entry)."""
        import randomizer_seeds
        self.boundary()
        storage = Path(randomize["storage"]).resolve()
        self.emit({"stage": "randomize", "state": "running"})
        ctx = SimpleNamespace(data_dir=str(storage), game_dir=str(Path(game).resolve()), manifest={})
        entry = randomizer_seeds.import_seed(self.setup, ctx, str(folder),
                                             lambda line: self.emit({"stage": "randomize", "detail": line.strip()}))
        self.emit({"stage": "randomize", "state": "complete", "seed": entry["id"]})
        return randomizer_seeds.seed_dir(storage, entry["id"]) / "out", entry

    def translation_command_ok(self, command, expected, game, hooks):
        """setup.recompile's translator command, checked by its parts (in process nothing else may run): python, recomp.py,
        the game's rpx, the output folder, then only the flags recompile() writes, each once: --mod-hooks (with code mods),
        --decomp-hooks <the package's list>, --randomizer with --expected-rpx-sha256 <64 hex> (a randomized game, #1011)."""
        if len(command) < 4 or Path(command[1]).resolve() != expected:
            return False
        if Path(command[2]).resolve() != (Path(game) / "code/cking.rpx").resolve():
            return False
        seen, rest = set(), list(command[4:])
        while rest:
            flag = rest.pop(0)
            if flag in seen:
                return False
            seen.add(flag)
            if flag == "--mod-hooks":
                if not hooks:
                    return False
            elif flag == "--decomp-hooks":
                if not rest or self.package.resolve() not in Path(rest[0]).resolve().parents:
                    return False
                rest.pop(0)
            elif flag == "--expected-rpx-sha256":
                if not rest or not re.fullmatch(r"[0-9a-f]{64}", rest[0]):
                    return False
                rest.pop(0)
            elif flag != "--randomizer":
                return False
        return hooks == ("--mod-hooks" in seen) and ("--randomizer" in seen) == ("--expected-rpx-sha256" in seen)

    def translate(self, game, hooks=False):
        """Validate the supported dump, resume verified C, or run setup.recompile.

        A paused or killed translation restarts its incomplete generation;
        completed translation is reused only after hashing every output file.
        hooks: translate with code-mod support (recomp.py --mod-hooks), the
        desktop setup's "code mods" choice; it is part of the identity, so both
        variants keep their own verified generation.
        """
        if type(hooks) is not bool:
            raise ValueError("The code-mod choice must be true or false")
        self.boundary()
        game = Path(game).resolve()
        self.setup.check_game_version(str(game))
        # Runtime/SDK updates must not repeat translation when its actual inputs
        # are unchanged. Include this host adapter because it controls invocation;
        # setup.py fixes the translator arguments and hook lists live beside it.
        inputs = {"adapter": self.hash_file(Path(__file__)),
                  "rpx": self.hash_file(game / "code/cking.rpx"),
                  "installer": self.hash_file(self.package / "tools/installer/setup.py"),
                  "rpx_reader": self.hash_file(self.package / "tools/rpx.py"),
                  "translator": self.hash_tree(self.package / "tools/recomp"),
                  "mod_hooks": hooks}
        # a decomp release translates with its function list (setup.decomp_hooks_file): part of the identity too
        decomp_list = self.package / "sdk/decomp_hooks.txt"
        if decomp_list.is_file():
            inputs["decomp_hooks"] = self.hash_file(decomp_list)
        # Bytecode/cache files are not part of the shipped translator identity.
        inputs["translator"] = {name: value for name, value in inputs["translator"].items()
                                if Path(name).suffix in (".py", ".txt", ".json")}
        identity = hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()
        stage = self.storage / ("translation-" + identity)
        state = stage / "complete.json"
        generated = stage / "gen"
        try:
            record = json.loads(state.read_text())
            outputs = self.hash_tree(generated)
            if record["identity"] == identity and outputs and outputs == record["outputs"]:
                self.emit({"stage": "translate", "state": "reused", **record["metrics"]})
                return generated
        except (OSError, ValueError, KeyError, TypeError):
            pass
        self.require_working_space()
        stage.mkdir(exist_ok=True)
        # An incomplete stage must never be mistaken for a completed generation.
        state.unlink(missing_ok=True)
        for leftover in stage.glob("pending-*"):
            shutil.rmtree(leftover)
        pending = stage / ("pending-" + uuid.uuid4().hex)
        started = time.monotonic()
        self.emit({"stage": "translate", "state": "running"})
        original = self.setup.run_logged

        def embedded(command, cwd=None, env=None, what="command"):
            expected = self.package / "tools/recomp/recomp.py"
            # setup starts its tools as `python -X utf8 tool.py ...` (#837); in process the interpreter's own
            # mode applies, and Android's Python already reads and writes UTF-8
            if command[1:3] == ["-X", "utf8"]:
                command = command[:1] + command[3:]
            if not self.translation_command_ok(command, expected, game, hooks):
                raise RuntimeError("unexpected subprocess requested by translation")
            argv, search = sys.argv, list(sys.path)
            try:
                sys.argv = command[1:]
                sys.path.insert(0, str(expected.parent))
                with self.translation_control():
                    runpy.run_path(str(expected), run_name="__main__")
            finally:
                sys.argv = argv
                sys.path[:] = search
            return ""

        self.setup.run_logged = embedded
        try:
            with (stage / "translation.log").open("w", encoding="utf-8") as log:
                with redirect_stdout(log), redirect_stderr(log):
                    count = self.setup.recompile(str(game), str(pending), **({"hooks": True} if hooks else {}))
            outputs = self.hash_tree(pending)
            if not outputs or not count:
                raise RuntimeError("translation produced no source files")
            if generated.exists():
                shutil.rmtree(generated)
            os.replace(pending, generated)
            metrics = {"source_files": count, "seconds": time.monotonic() - started,
                       "bytes": sum(path.stat().st_size for path in generated.rglob("*") if path.is_file())}
            atomic_json(state, {"identity": identity, "outputs": outputs, "metrics": metrics})
        finally:
            self.setup.run_logged = original
            if pending.exists():
                shutil.rmtree(pending)
        self.emit({"stage": "translate", "state": "complete", **metrics})
        self.boundary()
        return generated

    def compile(self, toolchain, manifest, generated, toolchain_identity, native_run,
                jobs=1, header_roots=None):
        """Call unchanged compile_gamecode with durable per-object checkpoints.

        native_run(command, env=..., cancel=...) returns (returncode, combined_output_bytes).
        toolchain_identity identifies the validated compiler/sysroot bundle.
        The host supplies all SDK header roots; system headers belong to that
        bundle. A pause cancels active native tools and retains verified objects.
        """
        self.boundary()
        if jobs < 1 or not toolchain_identity:
            raise ValueError("positive jobs and a validated toolchain identity required")
        generated = Path(generated).resolve()
        roots = [Path(path).resolve() for path in
                 (header_roots if header_roots is not None else self.gamecode_header_roots(manifest))]
        # Per object, by its inputs (as the desktop's code-objects cache): an object is reused when its source,
        # every header the game code can include, the compiler and the flags are unchanged. Not by the release
        # (port_revision) or the whole generated tree, so an app update recompiles only the sources that
        # changed. The installer counts by the code that makes the compile command. The compiler is known by its
        # bundle identity: its programs' folder (the APK's native-lib folder) gets a new random name on every app
        # update, so the command counts with that folder as a fixed name (as setup.object_cache does).
        native = os.path.dirname(toolchain.cc[0])
        command = [arg.replace(native, "<native-lib>") if native else arg for arg in toolchain.cc]
        identity = hashlib.sha256(json.dumps({
            "installer": self.compile_code_identity(),
            "headers": {str(path.relative_to(self.package)) if path.is_relative_to(self.package) else str(path):
                        self.hash_tree(path) for path in roots},
            "toolchain": toolchain_identity,
            "command": command, "environment": toolchain.env,
            "flags": manifest["gamecode_cflags"],
            "debug_info": os.environ.get("WWHD_SETUP_DEBUG_INFO", ""),
        }, sort_keys=True).encode()).hexdigest()
        stage = self.storage / ("compile-" + identity)
        objects = stage / "obj"
        objects.mkdir(parents=True, exist_ok=True)
        # One embedded setup worker owns this store. An app/process restart may
        # leave interrupted compiler temporaries, never a valid object.
        for leftover in objects.glob("*.pending-*"):
            leftover.unlink()
        for leftover in objects.glob("pending-*"):
            shutil.rmtree(leftover)
        event_lock = threading.Lock()
        stats = {"compiled": 0, "reused": 0}
        started = time.monotonic()
        # the sources compile_gamecode compiles (same selection), for "30/80" and a time estimate
        sources = sorted(generated.glob("code_*.c")) + [generated / "table.c", generated / "imports.c"]
        sizes = {path.name: path.stat().st_size for path in sources if path.is_file()}
        total = len(sources)
        bytes_done = {"compiled": 0, "reused": 0}

        def estimate():
            # compiled bytes per second of wall time (all workers together); big files go first,
            # so early estimates lean high
            elapsed = time.monotonic() - started
            remaining = sum(sizes.values()) - bytes_done["compiled"] - bytes_done["reused"]
            if stats["compiled"] < 3 or not bytes_done["compiled"] or elapsed <= 0:
                return None
            return round(remaining * elapsed / bytes_done["compiled"])

        def completed(state, source):
            with event_lock:
                stats[state] += 1
                bytes_done[state] += sizes.get(source.name, 0)
                event = {"stage": "compile", "state": state, "source": source.name,
                         "total": total, "jobs": jobs, **stats}
                eta = estimate()
                if eta is not None:
                    event["eta_seconds"] = eta
                self.emit(event)

        self.emit({"stage": "compile", "state": "started", "total": total, "jobs": jobs, **stats})

        def run(command, env=None, stdout=None, stderr=None, stdin=None):
            with event_lock:
                self.boundary()
            if "-c" not in command or "-o" not in command:
                raise RuntimeError("unexpected compiler command from shared installer")
            output_index = command.index("-o") + 1
            destination = Path(command[output_index])
            source = Path(command[command.index("-c") + 1])
            if destination.parent != objects or source.parent != generated:
                raise RuntimeError("compiler paths outside this stage")
            marker = destination.with_suffix(destination.suffix + ".json")
            source_sha = self.hash_file(source)
            try:
                record = json.loads(marker.read_text())
                if (record["identity"] == identity and record.get("source") == source_sha
                        and record["sha256"] == self.hash_file(destination)):
                    completed("reused", source)
                    return SimpleNamespace(returncode=0, stdout=b"")
            except (OSError, ValueError, TypeError, KeyError):
                pass
            self.require_working_space()
            marker.unlink(missing_ok=True)
            # Clang may create its own randomly named intermediate beside -o.
            # Isolate every command so killing it cannot leave those files or
            # let one parallel worker remove another worker's intermediates.
            temporary = objects / ("pending-" + uuid.uuid4().hex)
            temporary.mkdir()
            pending = temporary / destination.name
            command = list(command)
            command[output_index] = str(pending)
            try:
                code, output = self.run_native("compile", native_run, command, env)
                if code:
                    return SimpleNamespace(returncode=code, stdout=output)
                if not pending.is_file() or pending.stat().st_size == 0:
                    raise RuntimeError("compiler produced no object")
                with pending.open("rb") as stream:
                    os.fsync(stream.fileno())
                os.replace(pending, destination)
                atomic_json(marker, {"identity": identity, "source": source_sha, "sha256": self.hash_file(destination)})
                completed("compiled", source)
                return SimpleNamespace(returncode=0, stdout=output)
            finally:
                shutil.rmtree(temporary)

        original = self.setup.subprocess
        self.setup.subprocess = SimpleNamespace(run=run, PIPE=original.PIPE, STDOUT=original.STDOUT,
                                                DEVNULL=original.DEVNULL)
        try:
            with (stage / "compile.log").open("w", encoding="utf-8") as log:
                with redirect_stdout(log), redirect_stderr(log):
                    result = self.setup.compile_gamecode(toolchain, manifest, str(generated), str(objects), jobs)
        finally:
            self.setup.subprocess = original
        self.emit({"stage": "compile", "state": "complete", **stats,
                   "seconds": time.monotonic() - started,
                   "bytes": sum(Path(path).stat().st_size for path in result)})
        self.boundary()
        return result

    def gamecode_header_roots(self, manifest):
        """The header folders the game code is compiled against: the flags' -I{sdk}/... (the runtime's objects and
        libraries in sdk/ do not change an object)."""
        roots = []
        for flag in manifest.get("gamecode_cflags", []):
            if flag.startswith("-I{sdk}"):
                path = self.package / "sdk" / flag[len("-I{sdk}"):].lstrip("/")
                if path.is_dir():
                    roots.append(path)
        return roots or [self.package / "sdk"]

    def compile_code_identity(self):
        import inspect
        parts = []
        for name in ("compile_gamecode", "gamecode_compile_flags", "debug_info_flags", "sub", "fwd"):
            function = getattr(self.setup, name, None)
            try:
                parts.append(inspect.getsource(function) if function else "")
            except (OSError, TypeError):  # no source (frozen): the whole installer
                return self.hash_file(self.package / "tools/installer/setup.py")
        return hashlib.sha256("\0".join(parts).encode()).hexdigest()

    STAGE_PREFIXES = ("translation-", "compile-", "link-", "decomp-")

    def cleanup_stages(self, keep, records_root=None, log=None):
        """Removes this adapter's stage folders (translation-/compile-/link-<64 hex> in its storage) except `keep`
        and the link stages the selection records name (active, previous, normal: the game, its rollback and the
        game as it is). A record of another game version than the active one (the recompiled or the decomp version,
        after the player switched: AndroidGame drops it at that activation) keeps nothing, as the desktop removes the
        other version's game. Only folders this adapter creates; each removal is logged. Returns the removed names."""
        keep = {Path(path).resolve() for path in keep}
        named = set()
        if records_root is not None:
            active = None
            for record in ("active", "previous", "normal"):
                try:
                    value = json.loads((Path(records_root) / (record + ".json")).read_text())
                except (OSError, ValueError):
                    continue
                if not isinstance(value, dict):
                    continue
                if record == "active":
                    active = record_version(value)
                elif active is not None and record_version(value) != active:
                    continue
                for key in ("library", "randomizer_files", "game", "decomp_library"):
                    if isinstance(value.get(key), str):
                        named.add((Path(records_root) / value[key]).resolve())
        removed = []
        for stage in sorted(self.storage.iterdir()):
            name = stage.name
            prefix = next((p for p in self.STAGE_PREFIXES if name.startswith(p)), None)
            digest_part = name[len(prefix):] if prefix else ""
            if (not prefix or len(digest_part) != 64 or any(c not in "0123456789abcdef" for c in digest_part)
                    or stage.is_symlink() or not stage.is_dir()):
                continue
            resolved = stage.resolve()
            if resolved in keep or any(path == resolved or resolved in path.parents for path in named):
                continue
            size = sum(f.stat().st_size for f in stage.rglob("*") if f.is_file())
            shutil.rmtree(stage)
            removed.append(name)
            message = "removed old setup stage %s (%d MiB)" % (name, size >> 20)
            (log or (lambda text: None))(message)
            self.emit({"stage": "cleanup", "state": "removed", "folder": name, "bytes": size})
        return removed

    def link(self, toolchain, manifest, objects, toolchain_identity, native_run,
             sdk_roots=None):
        """Checkpoint unchanged setup.link_game without publishing an active game.

        A validated generation is returned for the host to ABI-check/load and
        activate. Failed linking never replaces an earlier generation.
        """
        self.boundary()
        if not objects or not toolchain_identity:
            raise ValueError("objects and a validated toolchain identity required")
        objects = [str(Path(path).resolve()) for path in objects]
        roots = [Path(path).resolve() for path in
                 (sdk_roots if sdk_roots is not None else [self.package / "sdk"])]
        identity = hashlib.sha256(json.dumps({
            "port_revision": self.port_revision,
            "installer": self.hash_file(self.package / "tools/installer/setup.py"),
            "objects": [{"path": path, "sha256": self.hash_file(Path(path))} for path in objects],
            "sdk": {str(path): self.hash_tree(path) for path in roots},
            "toolchain": toolchain_identity,
            "cxx": toolchain.cxx, "ar": toolchain.ar,
            "environment": toolchain.env, "response_files": toolchain.rsp,
            "link": manifest["link"],
        }, sort_keys=True).encode()).hexdigest()
        stage = self.storage / ("link-" + identity)
        stage.mkdir(exist_ok=True)
        library, marker = stage / "libgame.so", stage / "complete.json"
        try:
            record = json.loads(marker.read_text())
            if record["identity"] == identity and record["sha256"] == self.hash_file(library):
                self.emit({"stage": "link", "state": "reused", "bytes": library.stat().st_size})
                return library
        except (OSError, ValueError, KeyError, TypeError):
            pass
        self.require_working_space()
        marker.unlink(missing_ok=True)
        for leftover in stage.glob("pending-*"):
            shutil.rmtree(leftover)
        pending = stage / ("pending-" + uuid.uuid4().hex)
        pending.mkdir()
        candidate = pending / "libgame.so"
        started = time.monotonic()
        original = self.setup.run_logged

        def run(command, cwd=None, env=None, what="command"):
            self.boundary()
            if cwd is not None:
                raise RuntimeError("unexpected working directory from shared linker")
            self.require_working_space()
            code, output = self.run_native("link", native_run, command, env)
            if code:
                raise self.setup.SetupError(what + " failed:\n" + output.decode("utf-8", "replace"))
            return output.decode("utf-8", "replace")

        self.setup.run_logged = run
        try:
            with (stage / "link.log").open("w", encoding="utf-8") as log:
                with redirect_stdout(log), redirect_stderr(log):
                    self.setup.link_game(toolchain, manifest, objects, str(pending), str(candidate))
            if candidate.stat().st_size == 0:
                raise RuntimeError("linker produced an empty library")
            with candidate.open("rb") as stream:
                os.fsync(stream.fileno())
            candidate.chmod(0o400)
            os.replace(candidate, library)
            atomic_json(marker, {"identity": identity, "sha256": self.hash_file(library)})
        finally:
            self.setup.run_logged = original
            shutil.rmtree(pending)
        self.emit({"stage": "link", "state": "complete",
                   "seconds": time.monotonic() - started, "bytes": library.stat().st_size})
        self.boundary()
        return library
