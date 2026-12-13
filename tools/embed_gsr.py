#!/usr/bin/env python3
from pathlib import Path

source = Path("gsr/sgsr1/sgsr1_shader_mobile.frag").read_text(encoding="utf-8")
escaped = source.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n\n")
Path("gsr_shader_embedded.h").write_text(
    "#pragma once\nstatic const char* kGsrFragmentShader =\n" +
    '"' + escaped + '";\n',
    encoding="utf-8",
)
print("Generated gsr_shader_embedded.h")
