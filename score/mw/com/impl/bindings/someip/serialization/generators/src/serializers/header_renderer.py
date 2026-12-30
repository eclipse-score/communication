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

"""Render concrete serializers, runtime layouts and the library ABI."""

from collections.abc import Iterable
from pathlib import Path

from score.generators.cpp_datatypes.common.common_utils import generate_header_file_guard
from score.generators.cpp_datatypes.common.template_renderer import TemplateRenderer
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.cpp_model import (
    LayoutNode,
    SerializerEntry,
)


class HeaderRenderer:
    """Render serializer artifacts without writing files."""

    def __init__(self) -> None:
        """Load templates shipped alongside this module in Bazel runfiles."""
        self._renderer = TemplateRenderer(Path(__file__).with_name("templates"))

    def render_layout(
        self,
        path: str,
        *,
        includes: Iterable[str],
        nodes: Iterable[LayoutNode],
    ) -> str:
        """Render one datatype's already calculated layouts."""
        return self._renderer.render(
            "runtime_layout.h.j2",
            {
                "guard": generate_header_file_guard(path),
                "includes": sorted(includes),
                "nodes": nodes,
            },
        )

    def render_serializer_header(self, entry: SerializerEntry) -> str:
        """Declare one default-constructible serializer with its fixed layout."""
        return self._renderer.render(
            "serializer.h.j2",
            {"guard": generate_header_file_guard(entry.header_path), "entry": entry},
        )

    def render_serializer_source(self, entry: SerializerEntry) -> str:
        """Implement one serializer and its no-argument creation symbol."""
        return self._renderer.render("serializer.cpp.j2", {"entry": entry})

    def render_library_abi(self) -> str:
        """Export the shared descriptor and destruction symbol once per library."""
        return self._renderer.render("serializer_abi.cpp.j2", {})

    def render_library_exports(self) -> str:
        """Restrict shared-library exports to the Communication ABI symbols."""
        return self._renderer.render("serializer_exports.lds.j2", {})
