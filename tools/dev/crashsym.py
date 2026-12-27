"""crashsym.py <super3dx.exe of the SAME build, its .pdb beside it> <offset>... : function names for a log.txt CRASH report's super3dx.exe+0x... lines (Windows, dbghelp)."""
import ctypes, sys
from ctypes import wintypes as W
dbg = ctypes.WinDLL("dbghelp")
k = ctypes.WinDLL("kernel32")
h = k.GetCurrentProcess()
dbg.SymSetOptions(0x2 | 0x10)
dbg.SymInitialize(h, None, False)
dbg.SymLoadModuleEx.restype = ctypes.c_uint64
base = dbg.SymLoadModuleEx(h, None, sys.argv[1].encode(), None, ctypes.c_uint64(0x10000000), 0, None, 0)
class SI(ctypes.Structure):
    _fields_ = [("SizeOfStruct", W.ULONG), ("TypeIndex", W.ULONG), ("Reserved", ctypes.c_uint64 * 2), ("Index", W.ULONG), ("Size", W.ULONG),
                ("ModBase", ctypes.c_uint64), ("Flags", W.ULONG), ("Value", ctypes.c_uint64), ("Address", ctypes.c_uint64), ("Register", W.ULONG),
                ("Scope", W.ULONG), ("Tag", W.ULONG), ("NameLen", W.ULONG), ("MaxNameLen", W.ULONG), ("Name", ctypes.c_char * 256)]
for o in sys.argv[2:]:
    s = SI(); s.SizeOfStruct = 88; s.MaxNameLen = 255
    d = ctypes.c_uint64()
    ok = dbg.SymFromAddr(h, ctypes.c_uint64(base + int(o, 16)), ctypes.byref(d), ctypes.byref(s))
    print(o, (s.Name.decode() + "+0x%x" % d.value) if ok else "?")
