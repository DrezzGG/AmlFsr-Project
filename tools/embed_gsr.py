#!/usr/bin/env python3
"""Embed the Qualcomm SGSR1 fragment shader as adjacent C string literals."""
import json
from pathlib import Path

source = Path("gsr/sgsr1/sgsr1_shader_mobile.frag").read_text(encoding="utf-8")
lines = source.splitlines(keepends=True)
body = "\n".join(json.dumps(line, ensure_ascii=True) for line in lines)
header = (
    "#pragma once\n"
    "static const char* kGsrFragmentShader =\n"
    + body
    + ";\n"
)
Path("gsr_shader_embedded.h").write_text(header, encoding="utf-8")
print("Generated gsr_shader_embedded.h")
