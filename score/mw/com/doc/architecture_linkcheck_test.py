# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

import os
import shutil
import tempfile
from pathlib import Path

from sphinx.cmd.build import build_main


def _find_template() -> Path:
    source = Path(__file__).resolve().parent
    for parent in source.parents:
        candidate = parent / "bazel/toolchains/sphinx/template/conf.template.py"
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Cannot find bazel/toolchains/sphinx/template/conf.template.py")


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source_dir = root / "source"
        output_dir = root / "linkcheck"
        source_dir.mkdir()

        shutil.copy2(
            Path(__file__).resolve().with_name("architecture_overview.md"),
            source_dir / "index.md",
        )
        template = _find_template().read_text()
        (source_dir / "conf.py").write_text(
            template.replace("{PROJECT_NAME}", "mw::com architecture overview")
        )

        fontconfig_dir = root / "fontconfig"
        fontconfig_dir.mkdir()
        (fontconfig_dir / "fontconfig.properties.tpl").write_text("{font_path}\n")
        (fontconfig_dir / "LiberationSans-Regular.ttf").touch()
        os.environ["PLANTUML_BIN"] = "/bin/true"
        os.environ["GRAPHVIZ_DOT"] = "/bin/true"
        os.environ["FTA_METAMODEL_DIR"] = str(fontconfig_dir)
        os.environ["PLANTUML_FONTCONFIG_DIR"] = str(fontconfig_dir)
        return build_main(
            [
                "-b",
                "linkcheck",
                "-W",
                "-Dlinkcheck_ignore=^(?!https?://)",
                str(source_dir),
                str(output_dir),
            ]
        )


if __name__ == "__main__":
    raise SystemExit(main())
