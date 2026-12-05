#!/usr/bin/env python3
"""Compile every Forge shader with Microsoft's fxc compiler. No GPU needed.

  python check_shaders.py                 (Windows; needs the Windows SDK, which GitHub's Windows runners have)
  python check_shaders.py --extract-only  (just writes build/forge.hlsl and lists the entry points)
"""
import glob, os, re, subprocess, sys, tempfile

src = open('main.cpp', encoding='utf-8').read()
parts = re.findall(r'R"HLSL\((.*?)\)HLSL"', src, flags=re.S)
if not parts:
    sys.exit("no HLSL found in main.cpp")
hlsl = "".join(parts)
entries = re.findall(r'Compile\("(\w+)","(\w+)"\)', src)   # the same entry points the program compiles at startup
os.makedirs('build', exist_ok=True)
path = os.path.join('build', 'forge.hlsl')
open(path, 'w', encoding='utf-8').write(hlsl)
print("extracted %d bytes of HLSL, %d entry points: %s" % (len(hlsl), len(entries), ", ".join("%s:%s" % e for e in entries)))
if '--extract-only' in sys.argv:
    sys.exit(0)

def find_fxc():
    p = os.environ.get('FXC')
    if p and os.path.exists(p):
        return p
    pf = os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')
    found = sorted(glob.glob(os.path.join(pf, 'Windows Kits', '10', 'bin', '*', 'x64', 'fxc.exe')))
    return found[-1] if found else None

fxc = find_fxc()
if not fxc:
    print("fxc.exe not found. Install the Windows 10/11 SDK or set the FXC environment variable.")
    sys.exit(2)
print("using", fxc)
bad = 0
out = os.path.join(tempfile.gettempdir(), 'forge_shader.cso')
for entry, target in entries:
    r = subprocess.run([fxc, '/nologo', '/O3', '/E', entry, '/T', target, '/Fo', out, path], capture_output=True, text=True)
    text = (r.stdout + r.stderr).strip()
    print("%-9s %s  %s" % (entry, target, "ok" if r.returncode == 0 else "FAILED"))
    if text:
        print(text)
    if r.returncode != 0:
        bad += 1
print("%d of %d shaders failed" % (bad, len(entries)))
sys.exit(1 if bad else 0)
  
