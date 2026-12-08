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

"""Render compile-time member descriptions for completed C++ structs."""

from collections.abc import Iterable
from pathlib import Path, PurePosixPath
from typing import cast

from score.generators.cpp_datatypes.common.common_utils import generate_header_file_guard
from score.generators.cpp_datatypes.common.template_renderer import TemplateRenderer
from score.generators.cpp_datatypes.datatypes.cpp_model import CppHeaderModel, CppStruct

VISITOR_INCLUDE = "static_reflection_with_serialization/visitor/visit_as_struct.h"


def visitor_header_path(datatype_header_path: str) -> str:
    """Mirror the public datatype path beneath the visitor output root."""
    return str(PurePosixPath("datatype_visitors") / PurePosixPath(datatype_header_path).relative_to("datatype_headers"))


class VisitorRenderer:
    """Render standalone struct visitors without changing public datatype headers."""

    def __init__(self) -> None:
        """Load visitor templates shipped in Bazel runfiles."""
        self._renderer = TemplateRenderer(Path(__file__).with_name("templates"))

    def render(self, header: CppHeaderModel, *, includes: Iterable[str]) -> str:
        """Describe completed struct members and their nested visitor dependencies."""
        declaration = cast(CppStruct, header.declaration)
        members = ", ".join(member.name for member in declaration.fields)
        return self._renderer.render(
            "datatype_visitor.h.j2",
            {
                "header": header,
                "guard": generate_header_file_guard(visitor_header_path(header.path)),
                "includes": sorted(includes),
                "visitor_include": VISITOR_INCLUDE,
                "visitor_description": f"SCORE_STRUCT_VISITABLE({declaration.name}, {members})",
            },
        )
