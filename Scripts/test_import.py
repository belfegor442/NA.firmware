from pathlib import Path
import os
import sys

script_dir = Path(__file__).resolve().parent
repo_root = script_dir.parent
edk2_root = Path(os.environ.get("EDK2_ROOT", repo_root.parent / "edk2"))
python_root = edk2_root / "BaseTools" / "Source" / "Python"

if not python_root.is_dir():
    raise SystemExit(f"EDK II Python tools not found: {python_root}")

sys.path.insert(0, str(python_root))

try:
    from importlib import import_module
    import_module("build.build")
    print("Import OK")
except Exception as exc:
    raise SystemExit(f"Import error: {exc}")
