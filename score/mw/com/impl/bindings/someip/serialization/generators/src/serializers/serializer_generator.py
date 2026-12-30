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

"""Generate explicit SOME/IP layouts, a dual-ID factory and a member report."""

from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import cast
from uuid import UUID

from score.ecu_model.communication.service_interface import Attribute, Broadcast, Method, ServiceInterface
from score.ecu_model.data_types.array import ArrayDataType
from score.ecu_model.data_types.common import DataType, DataTypeSource
from score.ecu_model.data_types.enum import EnumDataType
from score.ecu_model.data_types.identifier import Identifier, QualifiedName
from score.ecu_model.data_types.primitives import PrimitiveDataType
from score.ecu_model.data_types.struct import StructDataType
from score.ecu_model.data_types.typedef import TypedefDataType
from score.generators.cpp_datatypes.common.common_utils import stable_identifier_hash
from score.generators.cpp_datatypes.common.output_writer import OutputWriter
from score.generators.cpp_datatypes.datatypes.cpp_model import CppField, CppHeaderModel, CppStruct
from score.generators.cpp_datatypes.datatypes.cpp_type_registry import CppTypeInfo, CppTypeRegistry
from score.generators.cpp_datatypes.datatypes.datatype_utils import DatatypeUtils
from score.generators.cpp_datatypes.datatypes.header_renderer import HeaderRenderer as DatatypeHeaderRenderer
from score.generators.cpp_datatypes.datatypes.primitive_type import register_primitive
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.element_layout import (
    ElementLayout,
    StringEncoding,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.header_renderer import (
    HeaderRenderer as LayoutHeaderRenderer,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.layout_calculator import (
    calculate_interface_layouts,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.layout_json_renderer import (
    LayoutJsonRenderer,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.cpp_model import (
    LayoutElement,
    LayoutNode,
    SerializerEntry,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.header_renderer import HeaderRenderer
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_collector import (
    SerializerCollector,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.visitor_renderer import (
    VisitorRenderer,
    visitor_header_path,
)

_OUTPUT_ROOT = PurePosixPath("someip/serialization")


def _datatype_id(datatype: DataType) -> str:
    return f"builtin:{datatype.value}" if isinstance(datatype, PrimitiveDataType) else datatype.fully_qualified_name


@dataclass
class _Payload:
    """An interface member's generated or referenced payload datatype."""

    member: Attribute | Broadcast | Method
    direction: str | None
    datatype: DataType


def _collect_interface_payloads(service: ServiceInterface) -> tuple[_Payload, ...]:
    """Collect one design's roots, retaining synthesized types in the model registry."""
    design = service.design_element
    members = []
    namespace = QualifiedName((*design.namespace.names, design.name))
    for member in (*design.attributes.values(), *design.broadcasts.values(), *design.methods.values()):
        if isinstance(member, Attribute):
            source = member.data_type
            if not isinstance(source, ArrayDataType) or not source.is_inline:
                members.append(_Payload(member, None, cast(DataType, source)))
                continue
        if isinstance(member, Method):
            context = f"{service.name.as_str}.{member.name.as_str}"
            if member.fire_and_forget and member.outputs:
                raise ValueError(f"{context}: fire-and-forget methods cannot have outputs")
            if member.fire_and_forget and member.error_return_codes is not None:
                raise ValueError(f"{context}: fire-and-forget methods cannot declare errors")
            directions = ("request",) if member.fire_and_forget else ("request", "response")
        else:
            directions = (None,)
        for direction in directions:
            if direction is not None:
                suffix = f"_Method{direction.capitalize()}"
            else:
                suffix = "_FieldArray" if isinstance(member, Attribute) else "_Event"
            stem = member.name.as_str.replace(":", "_").rstrip("_")
            name = Identifier(f"{stem}{suffix}")
            if isinstance(member, Attribute):
                source = cast(ArrayDataType, member.data_type)
                datatype = ArrayDataType(
                    name=name,
                    namespace=namespace,
                    source_kind=source.source_kind,
                    source_uri=source.source_uri,
                    is_inline=False,
                    data_type=source.data_type,
                    dimension_min=source.dimension_min,
                    dimension_max=source.dimension_max,
                    deployment_properties=dict(service.attribute_deployment_properties[member.name]),
                )
            else:
                fields = member.inputs if isinstance(member, Method) and direction == "request" else member.outputs
                if not fields:
                    continue
                datatype = StructDataType(
                    name=name,
                    namespace=namespace,
                    source_kind=DataTypeSource.FRANCA,
                    fields=tuple(fields),
                )
            members.append(_Payload(member, direction, datatype))
    return tuple(members)


def _datatype_header_callback(
    output_dir: Path,
    visitor_dependencies: dict[str, set[str]],
) -> Callable[[CppHeaderModel], None]:
    renderer = DatatypeHeaderRenderer()
    visitor_renderer = VisitorRenderer()
    writer = OutputWriter(output_dir)

    def on_header_ready(header: CppHeaderModel) -> None:
        writer.write(header.path, renderer.render(header))
        includes = {visitor for include in header.includes for visitor in visitor_dependencies.get(include, ())}
        if isinstance(header.declaration, CppStruct):
            path = visitor_header_path(header.path)
            writer.write(path, visitor_renderer.render(header, includes=includes))
            visitor_dependencies[header.path] = {path}
        else:
            visitor_dependencies[header.path] = includes

    return on_header_ready


class _LayoutBuilder:
    """Build and validate each actual type/configuration pair once, dependencies first."""

    def __init__(self, registry: CppTypeRegistry) -> None:
        self.registry = registry
        self.nodes: dict[tuple[str, str], LayoutNode] = {}
        self.referenced_nodes: set[tuple[str, str]] = set()

    def build(self, datatype: DataType, configuration: ElementLayout, context: str) -> tuple[CppTypeInfo, LayoutNode]:
        length_field_bytes = 0
        if isinstance(datatype, PrimitiveDataType):
            if datatype is PrimitiveDataType.STRING:
                if configuration.string_encoding is not StringEncoding.UTF8:
                    raise ValueError(
                        f"{context}: {configuration.string_encoding.value} string serialization is not supported yet"
                    )
                length_field_bytes = configuration.string_length_field_bytes
                if length_field_bytes not in (1, 2, 4):
                    raise ValueError(
                        f"{context}: string serialization with length field width {length_field_bytes} "
                        "is not supported yet; supported widths are 1, 2, 4"
                    )
            type_info = register_primitive(datatype, self.registry)
            namespace = f"someip_layouts::builtin_datatypes::type_{datatype.value}"
            datatype_path = PurePosixPath("builtin_datatypes") / f"{datatype.value}.h"
        elif isinstance(datatype, (ArrayDataType, EnumDataType, StructDataType, TypedefDataType)):
            type_info = self.registry.named_types[datatype.fully_qualified_name]
            if isinstance(datatype, TypedefDataType):
                return type_info, self.build(datatype.data_type, configuration, context)[1]
            namespace = f"someip_layouts::complex_datatypes{type_info.cpp_type_name}"
            datatype_path = PurePosixPath("complex_datatypes") / PurePosixPath(
                cast(CppHeaderModel, type_info.header_model).path
            ).relative_to("datatype_headers")
        else:
            raise ValueError(f"{context}: {type(datatype).__name__} serialization is not supported yet")

        key = (type_info.cpp_type_name, configuration.layout_id)
        existing = self.nodes.get(key)
        if existing is not None:
            return type_info, existing

        is_struct = isinstance(datatype, StructDataType)
        header_path = str(_OUTPUT_ROOT / "layouts" / datatype_path)
        fields = ()
        nested = None
        if isinstance(datatype, ArrayDataType):
            nested = self._array_element(datatype, configuration, context)
            length_field_bytes = configuration.vector_length_field_bytes
        if is_struct:
            if configuration.struct_length_field_bytes != 0:
                raise ValueError(f"{context}: nonzero struct length prefixes are not supported yet")
            declaration = cast(CppStruct, cast(CppHeaderModel, type_info.header_model).declaration)
            fields = tuple(
                self._field_layout(member, configuration, f"{context}.{member.name}") for member in declaration.fields
            )
        node = LayoutNode(
            name=f"k{configuration.layout_id}",
            datatype_id=_datatype_id(datatype),
            configuration=configuration,
            default_layout=LayoutElement(length_field_bytes, nested),
            is_struct=is_struct,
            fields=fields,
            header_path=header_path,
            namespace=namespace,
        )
        self.nodes[key] = node
        return type_info, node

    def _array_element(
        self,
        datatype: ArrayDataType,
        configuration: ElementLayout,
        context: str,
    ) -> LayoutNode:
        width = configuration.vector_length_field_bytes
        if width not in (1, 2, 4):
            raise ValueError(
                f"{context}: array serialization with length field width {width} "
                "is not supported yet; supported widths are 1, 2, 4"
            )
        node = self.build(datatype.data_type, configuration, f"{context}[]")[1]
        self.referenced_nodes.add((node.namespace, node.name))
        return node

    def _field_layout(self, member: CppField, configuration: ElementLayout, context: str) -> LayoutElement:
        datatype = member.source_type
        if isinstance(datatype, ArrayDataType) and datatype.is_inline:
            return LayoutElement(
                configuration.vector_length_field_bytes,
                self._array_element(datatype, configuration, context),
            )
        node = self.build(datatype, configuration, context)[1]
        nested = node if node.is_struct else node.default_layout.nested
        if nested is not None:
            self.referenced_nodes.add((nested.namespace, nested.name))
        return LayoutElement(node.default_layout.length_field_bytes, nested)


class SerializerGenerator:
    """Generate interface artifacts from one dependency-local datatype registry."""

    def generate(self, output_dir: Path) -> None:
        services = SerializerCollector.collect()
        payloads: dict[UUID, tuple[_Payload, ...]] = {}
        datatype_roots: list[DataType] = []
        deployments: dict[UUID, list[tuple[ServiceInterface, dict[UUID, ElementLayout]]]] = {}
        service_layouts = []

        # Collect roots once per design and group its deployment layouts.
        for service in services:
            design = service.design_element
            if design.id not in payloads:
                payloads[design.id] = _collect_interface_payloads(service)
                datatype_roots.extend(payload.datatype for payload in payloads[design.id])
            layouts = calculate_interface_layouts(service)
            service_layout = (service, layouts)
            service_layouts.append(service_layout)
            deployments.setdefault(design.id, []).append(service_layout)

        # Build shared C++ types directly from the collected roots.
        visitor_dependencies: dict[str, set[str]] = {}
        type_registry = DatatypeUtils.build_type_registry(
            datatype_roots,
            _datatype_header_callback(output_dir, visitor_dependencies),
            emit_base_headers=False,
        )
        builder = _LayoutBuilder(type_registry)
        entries: dict[tuple[str, str], SerializerEntry] = {}
        member_datatype_ids: dict[UUID, str | dict[str, str]] = {}
        root_nodes = set()
        # Build serializer entries and report bindings in one payload pass.
        for design_id, members in payloads.items():
            for payload in members:
                datatype_id = _datatype_id(payload.datatype)
                datatype_hash = stable_identifier_hash(datatype_id)
                if payload.direction is None:
                    member_datatype_ids[payload.member.id] = datatype_id
                else:
                    cast(dict[str, str], member_datatype_ids.setdefault(payload.member.id, {}))[payload.direction] = (
                        datatype_id
                    )
                for service, layouts in deployments[design_id]:
                    context = f"{service.name.as_str}.{payload.member.name.as_str}"
                    if payload.direction is not None:
                        context = f"{context}.{payload.direction}"
                    configuration = layouts[payload.member.id]
                    type_info, layout = builder.build(payload.datatype, configuration, context)
                    includes = set(type_info.required_includes)
                    includes.add(layout.header_path)
                    includes.update(
                        visitor
                        for include in type_info.required_includes
                        for visitor in visitor_dependencies.get(include, ())
                    )
                    root_nodes.add((layout.namespace, layout.name))
                    entries[(datatype_id, configuration.layout_id)] = SerializerEntry(
                        datatype_id,
                        type_info,
                        layout,
                        datatype_hash,
                        stable_identifier_hash(configuration.layout_id),
                        tuple(sorted(includes)),
                    )

        headers: dict[str, list[LayoutNode]] = {}
        for node in builder.nodes.values():
            if not node.is_struct:
                key = (node.namespace, node.name)
                if key not in root_nodes and key not in builder.referenced_nodes:
                    continue
            headers.setdefault(node.header_path, []).append(node)

        renderer = HeaderRenderer()
        writer = OutputWriter(output_dir)
        for path, nodes in headers.items():
            dependencies = {
                element.nested.header_path
                for node in nodes
                for element in (node.default_layout, *node.fields)
                if element.nested is not None
            }
            writer.write(path, renderer.render_layout(path, includes=dependencies, nodes=nodes))
        for entry in entries.values():
            writer.write(entry.header_path, renderer.render_serializer_header(entry))
            writer.write(entry.source_path, renderer.render_serializer_source(entry))
        writer.write(str(_OUTPUT_ROOT / "serializer_abi.cpp"), renderer.render_library_abi())
        writer.write(str(_OUTPUT_ROOT / "serializer_exports.lds"), renderer.render_library_exports())
        # Layout configs are only needed when serializers are generated.
        if entries:
            configurations = {
                layout.layout_id: layout for _, member_layouts in service_layouts for layout in member_layouts.values()
            }
            selected = tuple(configurations[key] for key in sorted(configurations))
            reference_path = str(_OUTPUT_ROOT / "layout_configs.h")
            writer.write(reference_path, LayoutHeaderRenderer().render(reference_path, selected))
        # Always emit the report, including empty payloads and empty service selections.
        writer.write(
            str(_OUTPUT_ROOT / "member_layouts.json"),
            LayoutJsonRenderer().render(service_layouts, member_datatype_ids),
        )
