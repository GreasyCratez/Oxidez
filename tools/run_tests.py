#!/usr/bin/env python3
"""Compile and run the tests with the SDK's own compiler.   python tools/run_tests.py"""
import os
import subprocess
import sys

PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
venv = os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts" if os.name == "nt" else "bin", "python" + (".exe" if os.name == "nt" else "3"))

os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
exe = os.path.join(PROJ, "build", "engine_test.exe")
cmd = [venv, "-m", "ziglang", "c++", "-std=c++17", "-O2", "-DGC_MEMORY_CHECK", "-I" + os.path.join(SDK, "framework"), "-I" + os.path.join(PROJ, "src"),
       os.path.join(PROJ, "tests", "engine_test.cpp"), "-o", exe]
if subprocess.call(cmd):
    sys.exit("test build failed")
sys.exit(subprocess.call([exe]))
