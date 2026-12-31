#!/usr/bin/env python3
"""Render the demo sounds to build/demos/.   python tools/demos.py"""
import os
import subprocess
import sys

PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
venv = os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts" if os.name == "nt" else "bin", "python" + (".exe" if os.name == "nt" else "3"))

os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
exe = os.path.join(PROJ, "build", "demos.exe")
cmd = [venv, "-m", "ziglang", "c++", "-std=c++17", "-O2", "-I" + os.path.join(SDK, "framework"), "-I" + os.path.join(PROJ, "src"),
       os.path.join(PROJ, "tests", "demos.cpp"), "-o", exe]
if subprocess.call(cmd):
    sys.exit("test build failed")
sys.exit(subprocess.call([exe, os.path.join(PROJ, "build", "demos")]))
