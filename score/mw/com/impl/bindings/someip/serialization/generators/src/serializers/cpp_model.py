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

"""Completed layout nodes and factory entries consumed by serializer renderers."""

from dataclasses import dataclass

from score.generators.cpp_datatypes.datatypes.cpp_type_registry import CppTypeInfo
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.element_layout import ElementLayout


@dataclass(frozen=True)
class LayoutElement:
    """One runtime element, optionally referencing its sub-structure or array element."""

    length_field_bytes: int
    nested: "LayoutNode | None" = None


@dataclass(frozen=True)
class LayoutNode:
    """One cached runtime layout and its members in visitor order."""

    name: str
    datatype_id: str
    configuration: ElementLayout
    default_layout: LayoutElement
    is_struct: bool
    fields: tuple[LayoutElement, ...]
    header_path: str
    namespace: str


@dataclass(frozen=True)
class SerializerEntry:
    """One concrete serializer for a supported datatype and layout pair."""

    datatype_id: str
    type_info: CppTypeInfo
    layout: LayoutNode
    datatype_hash: str
    layout_hash: str
    includes: tuple[str, ...]

    @property
    def suffix(self) -> str:
        """Return the suffix consumed by the Communication loader."""
        return f"{self.datatype_hash}_{self.layout_hash}"

    @property
    def class_name(self) -> str:
        """Return the concrete C++ implementation name."""
        return f"Serializer_{self.suffix}"

    @property
    def header_path(self) -> str:
        """Return the generated implementation header path."""
        return f"someip/serialization/serializers/serializer_{self.suffix}.h"

    @property
    def source_path(self) -> str:
        """Return the independently compiled implementation path."""
        return f"someip/serialization/serializers/serializer_{self.suffix}.cpp"
