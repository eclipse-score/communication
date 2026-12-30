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

"""Produce service models, bindings and visitor headers for C++ integration tests."""

import argparse
import json
import pickle
from itertools import product
from pathlib import Path

from score.ecu_model.common.version import Version
from score.ecu_model.communication.binding import CommunicationBinding, NetworkKind, ProtocolKind
from score.ecu_model.communication.service_interface import (
    Attribute,
    Broadcast,
    InterfaceDefinition,
    Method,
    ServiceInterface,
)
from score.ecu_model.data_types.array import ArrayDataType
from score.ecu_model.data_types.common import DataTypeSource
from score.ecu_model.data_types.composite import DataTypeField
from score.ecu_model.data_types.enum import EnumDataType, EnumValue
from score.ecu_model.data_types.identifier import Identifier
from score.ecu_model.data_types.primitives import PrimitiveDataType
from score.ecu_model.data_types.struct import StructDataType
from score.ecu_model.data_types.typedef import TypedefDataType
from score.ecu_model.model import ModelRegistry
from score.generators.cpp_datatypes.datatypes.datatype_utils import DatatypeUtils
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator import (
    _datatype_header_callback,
)
from score.generators.cpp_datatypes.test.datatypes.integration.create_test_model import create_datatypes


def _write_serializer_model(output: Path, *, with_strings: bool = False) -> None:
    namespace = "example.serialization"
    child = StructDataType(
        name="Child",
        namespace=namespace,
        source_kind=DataTypeSource.FRANCA,
        fields=[
            DataTypeField(name="number", data_type=PrimitiveDataType.UINT16),
            DataTypeField(name="signed_value", data_type=PrimitiveDataType.INT16),
            DataTypeField(name="enabled", data_type=PrimitiveDataType.BOOL),
        ],
    )
    base = StructDataType(
        name="Base",
        namespace=namespace,
        source_kind=DataTypeSource.FRANCA,
        fields=[DataTypeField(name="inherited", data_type=PrimitiveDataType.UINT16)],
    )
    mode = EnumDataType(
        name="Mode",
        namespace=namespace,
        source_kind=DataTypeSource.FRANCA,
        size=16,
        signed=False,
        values=[EnumValue(name="Ready", value=0x1234)],
    )
    count = TypedefDataType(
        name="Count",
        namespace=namespace,
        source_kind=DataTypeSource.FRANCA,
        data_type=PrimitiveDataType.UINT16,
    )
    payload = StructDataType(
        name="Payload",
        namespace=namespace,
        source_kind=DataTypeSource.FRANCA,
        extends=base,
        fields=[
            DataTypeField(name="sequence", data_type=PrimitiveDataType.UINT32),
            DataTypeField(name="child", data_type=child),
            DataTypeField(name="mode", data_type=mode),
            DataTypeField(name="count", data_type=count),
            DataTypeField(name="ratio", data_type=PrimitiveDataType.FLOAT),
            DataTypeField(name="measurement", data_type=PrimitiveDataType.DOUBLE),
            DataTypeField(name="flag", data_type=PrimitiveDataType.BOOL),
        ],
    )
    attribute = Attribute(name=Identifier("sample"), data_type=payload)
    attributes = [
        attribute,
        Attribute(name=Identifier("sequence"), data_type=PrimitiveDataType.UINT32),
        Attribute(name=Identifier("mode"), data_type=mode),
        Attribute(name=Identifier("count"), data_type=count),
    ]
    inline_properties = {}
    if not with_strings:
        for width, prefix in product((1, 2, 4), ("", "Fixed")):
            inline_name = Identifier(f"inline{prefix}Samples{width}")
            attributes.append(
                Attribute(
                    name=inline_name,
                    data_type=ArrayDataType(
                        is_inline=True,
                        source_kind=DataTypeSource.FRANCA,
                        data_type=PrimitiveDataType.UINT16,
                        dimension_min=3 if prefix else None,
                        dimension_max=3 if prefix else None,
                    ),
                )
            )
            inline_properties[inline_name] = {
                "SomeIpArrayMinLength": 0,
                "SomeIpArrayMaxLength": 3,
                "SomeIpArrayLengthWidth": width,
            }
            arrays = {
                name: ArrayDataType(
                    name=f"{prefix}{name}{width}",
                    namespace=namespace,
                    source_kind=DataTypeSource.FRANCA,
                    data_type=element,
                    dimension_min=maximum if prefix else minimum,
                    dimension_max=maximum,
                    deployment_properties={"SomeIpArrayLengthWidth": width},
                )
                for name, element, minimum, maximum in (
                    ("Samples", PrimitiveDataType.UINT16, 1, 3),
                    ("Children", child, 0, 2),
                    ("Modes", mode, 0, 2),
                    ("Zero", PrimitiveDataType.BOOL, 0, 0),
                    ("Octets", PrimitiveDataType.UINT8, 0, 256),
                )
            }
            matrix = ArrayDataType(
                name=f"{prefix}Matrix{width}",
                namespace=namespace,
                source_kind=DataTypeSource.FRANCA,
                data_type=arrays["Samples"],
                dimension_min=2 if prefix else 0,
                dimension_max=2,
                deployment_properties={"SomeIpArrayLengthWidth": width},
            )
            values = TypedefDataType(
                name=f"{prefix}Values{width}",
                namespace=namespace,
                source_kind=DataTypeSource.FRANCA,
                data_type=arrays["Samples"],
            )
            array_payload = StructDataType(
                name=f"{prefix}ArrayPayload{width}",
                namespace=namespace,
                source_kind=DataTypeSource.FRANCA,
                fields=[
                    DataTypeField(name="samples", data_type=arrays["Samples"]),
                    DataTypeField(
                        name="children",
                        data_type=ArrayDataType(
                            is_inline=True,
                            source_kind=DataTypeSource.FRANCA,
                            data_type=child,
                        ),
                        deployment_properties={"SomeIpArrayMinLength": 2 if prefix else 0, "SomeIpArrayMaxLength": 2},
                    ),
                    DataTypeField(name="modes", data_type=arrays["Modes"]),
                    DataTypeField(name="rows", data_type=matrix),
                    DataTypeField(name="zero", data_type=arrays["Zero"]),
                    DataTypeField(name="flag", data_type=PrimitiveDataType.BOOL),
                ],
            )
            attributes.extend(
                Attribute(name=Identifier(f"{prefix}{name}{width}"), data_type=datatype)
                for name, datatype in (
                    *arrays.items(),
                    ("Matrix", matrix),
                    ("Values", values),
                    ("ArrayPayload", array_payload),
                )
            )
    if with_strings:
        text = TypedefDataType(
            name="Text", namespace=namespace, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.STRING
        )
        string_child = StructDataType(
            name="StringChild",
            namespace=namespace,
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="text", data_type=text),
                DataTypeField(name="number", data_type=PrimitiveDataType.UINT16),
            ],
        )
        string_payload = StructDataType(
            name="StringPayload",
            namespace=namespace,
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="text", data_type=PrimitiveDataType.STRING),
                DataTypeField(name="child", data_type=string_child),
                DataTypeField(name="flag", data_type=PrimitiveDataType.BOOL),
            ],
        )
        attributes.extend(
            (
                Attribute(name=Identifier("text"), data_type=PrimitiveDataType.STRING),
                Attribute(name=Identifier("text_alias"), data_type=text),
                Attribute(name=Identifier("string_sample"), data_type=string_payload),
            )
        )
        for width in (1, 2, 4):
            texts = ArrayDataType(
                name=f"Texts{width}",
                namespace=namespace,
                source_kind=DataTypeSource.FRANCA,
                data_type=text,
                dimension_min=0,
                dimension_max=2,
                deployment_properties={"SomeIpArrayLengthWidth": width},
            )
            attributes.append(Attribute(name=Identifier(f"texts{width}"), data_type=texts))
    broadcasts = [
        Broadcast(name="emptyChanged"),
        Broadcast(name="countChanged", outputs=[DataTypeField(name="value", data_type=count)]),
        Broadcast(
            name="changed:first",
            outputs=[
                DataTypeField(name="sequence", data_type=PrimitiveDataType.UINT32),
                DataTypeField(name="child", data_type=child),
                DataTypeField(
                    name="samples",
                    data_type=ArrayDataType(
                        is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16
                    ),
                    deployment_properties={
                        "SomeIpArrayMinLength": 0,
                        "SomeIpArrayMaxLength": 3,
                        "SomeIpArrayLengthWidth": 2,
                    },
                ),
                DataTypeField(name="crc", data_type=PrimitiveDataType.UINT8),
            ],
        ),
        Broadcast(
            name="itemsChanged",
            outputs=[
                DataTypeField(
                    name="items",
                    data_type=ArrayDataType(
                        is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16
                    ),
                    deployment_properties={
                        "SomeIpArrayMinLength": 0,
                        "SomeIpArrayMaxLength": 3,
                        "SomeIpArrayLengthWidth": 1,
                    },
                )
            ],
        ),
    ]
    methods = []
    if not with_strings:
        methods = [
            Method(name="empty"),
            Method(name="emptyNotify", fire_and_forget=True),
            Method(name="requestOnly", inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)]),
            Method(
                name="exchange:first",
                inputs=[
                    DataTypeField(name="sequence", data_type=PrimitiveDataType.UINT32),
                    DataTypeField(name="child", data_type=child),
                    DataTypeField(
                        name="samples",
                        data_type=ArrayDataType(
                            is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16
                        ),
                        deployment_properties={
                            "SomeIpArrayMinLength": 0,
                            "SomeIpArrayMaxLength": 3,
                            "SomeIpArrayLengthWidth": 2,
                        },
                    ),
                ],
                outputs=[
                    DataTypeField(name="mode", data_type=mode),
                    DataTypeField(name="count", data_type=count),
                    DataTypeField(name="accepted", data_type=PrimitiveDataType.BOOL),
                ],
                error_return_codes=EnumDataType(
                    name="MethodErrors",
                    source_kind=DataTypeSource.FRANCA,
                    values=[EnumValue(name="Busy", value=33)],
                ),
            ),
            Method(
                name="notify",
                inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                fire_and_forget=True,
            ),
        ]
    design = InterfaceDefinition(
        name=Identifier("Telemetry"),
        version=Version(),
        attributes={member.name: member for member in attributes},
        broadcasts={member.name: member for member in broadcasts},
        methods={member.name: member for member in methods},
    )
    services = {}
    for width in (1, 2, 4) if with_strings else (4,):
        for name, endian in (("Big", "be"), ("Little", "le"), ("Reuse", "be")):
            service = ServiceInterface(
                name=Identifier(f"{name}{width}" if with_strings else name),
                design_element=design,
                deployment_binding=CommunicationBinding(protocol=ProtocolKind.ARA_COM, network=NetworkKind.SOMEIP),
                attribute_deployment_properties={
                    member.name: {
                        **inline_properties.get(member.name, {}),
                        "SomeIpAttributeEndianess": endian,
                        "SomeIpStringEncoding": "utf8",
                        "SomeIpStringLengthWidth": width,
                    }
                    for member in attributes
                },
                broadcast_deployment_properties={
                    member.name: {
                        "SomeIpBroadcastEndianess": endian,
                        "outputs#arguments": {
                            field.name.as_str: dict(field.deployment_properties) for field in member.outputs
                        },
                    }
                    for member in broadcasts
                },
                method_deployment_properties={
                    member.name: {
                        "SomeIpMethodEndianess": endian,
                        "inputs#arguments": {
                            field.name.as_str: dict(field.deployment_properties) for field in member.inputs
                        },
                        "outputs#arguments": {
                            field.name.as_str: dict(field.deployment_properties) for field in member.outputs
                        },
                    }
                    for member in methods
                },
            )
            services[service.id] = service
    output.write_bytes(pickle.dumps({"data_types": {payload.id: payload}, "service_interfaces": services}))


def _write_serializer_suffixes(source: Path, output: Path) -> None:
    report = json.loads(source.read_text(encoding="utf-8"))["service_interfaces"]
    declarations = ["#pragma once", "namespace serializer_fixture {"]
    for deployment, categories in report.items():
        for category, members in categories.items():
            for member, bindings in members.items():
                for binding in bindings.values():
                    directions = binding.items() if category == "methods" else (("", binding),)
                    for direction, identifiers in directions:
                        if identifiers is None:
                            continue
                        name = "_".join(part for part in (deployment, member, direction) if part)
                        name = name.replace(".", "_").replace(":", "_")
                        suffix = identifiers["datatype_id"] + "_" + identifiers["layout_id"]
                        declarations.append(f'inline constexpr char k{name}[] = "{suffix}";')
    declarations.append("}")
    output.write_text("\n".join(declarations) + "\n", encoding="utf-8")


def main() -> None:
    """Write service models, serializer bindings or visitors for integration tests."""
    argument_parser = argparse.ArgumentParser(description=__doc__)
    argument_parser.add_argument("--output", type=Path, required=True)
    argument_parser.add_argument("--with-services", action="store_true")
    argument_parser.add_argument("--with-strings", action="store_true")
    argument_parser.add_argument("--visitor-output", action="store_true")
    argument_parser.add_argument("--bindings-json", type=Path)
    arguments = argument_parser.parse_args()
    if arguments.bindings_json is not None:
        _write_serializer_suffixes(arguments.bindings_json, arguments.output)
        return
    if arguments.with_services:
        _write_serializer_model(arguments.output, with_strings=arguments.with_strings)
        return
    if arguments.visitor_output:
        create_datatypes()
        DatatypeUtils.build_type_registry(
            ModelRegistry.get_all_datatypes().values(), _datatype_header_callback(arguments.output, {})
        )


if __name__ == "__main__":
    main()
