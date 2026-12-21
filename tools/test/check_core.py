"""Says whether build.py's CORE_TODAY is still the core_hash() of the tools (run it before a release): when a core file changed since, the
data may have changed too, and CORE_SAME_TODAY's builds would keep data that is no longer right. Exit code 1 when it is stale."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
import build  # noqa: E402

now = build.core_hash()
if now == build.CORE_TODAY:
    print("CORE_TODAY is current")
    sys.exit(0)
print("CORE_TODAY is stale: core_hash() is now\n    %s\nIf the data is still the same (compare data/ byte for byte), set CORE_TODAY to it; if not, also empty CORE_SAME_TODAY." % now)
sys.exit(1)
