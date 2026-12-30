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

"""Verify explicit layouts, configuration reuse and unsupported payload diagnostics."""

import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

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
from score.ecu_model.data_types.identifier import Identifier, QualifiedName
from score.ecu_model.data_types.primitives import PrimitiveDataType
from score.ecu_model.data_types.struct import StructDataType
from score.ecu_model.data_types.typedef import TypedefDataType
from score.ecu_model.data_types.union import UnionDataType
from score.ecu_model.model import ModelElement, ModelRegistry
from score.generators.cpp_datatypes.common.common_utils import stable_identifier_hash
from score.generators.cpp_datatypes.datatypes.datatype_utils import DatatypeUtils
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.element_layout import (
    ByteOrder,
    ElementLayout,
    StringEncoding,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.layout_calculator import (
    calculate_interface_layouts,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.layout_json_renderer import (
    LayoutJsonRenderer,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_collector import (
    SerializerCollector,
)
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator import (
    SerializerGenerator,
    _LayoutBuilder,
)


class SerializerGeneratorTest(unittest.TestCase):
    def test_identifier_hash_preserves_raw_id_distinctions(self):
        self.assertEqual(stable_identifier_hash(""), "e3b0c44298fc1c149afbf4c8996fb924")
        identifiers = ("builtin:uint16", "example.Payload", "example.payload", "example.PayloadAlias")
        hashes = {stable_identifier_hash(identifier) for identifier in identifiers}
        self.assertEqual(len(hashes), len(identifiers))
        for digest in hashes:
            self.assertRegex(digest, r"^[0-9a-f]{32}$")

    def setUp(self):
        ModelRegistry.elements.clear()
        self.addCleanup(ModelRegistry.elements.clear)

    def test_concrete_serializer_factory_and_report_share_hashes(self):
        files = self._generate([self._service(PrimitiveDataType.UINT16)])
        datatype_hash = stable_identifier_hash("builtin:uint16")
        layout_hash = stable_identifier_hash("BigEndian_8_4_4_0_Utf8")
        suffix = f"{datatype_hash}_{layout_hash}"
        source = files[f"someip/serialization/serializers/serializer_{suffix}.cpp"]
        header = files[f"someip/serialization/serializers/serializer_{suffix}.h"]
        self.assertIn(f"CreateSerializer_{suffix}() noexcept", source)
        self.assertIn(f"class Serializer_{suffix} final", header)
        self.assertIn("score::Result<void>", source)
        self.assertIn("serializer_.DeSerialize(buffer, decoded)", source)
        report = json.loads(files["someip/serialization/member_layouts.json"])
        self.assertEqual(
            report["service_interfaces"]["Deployment"]["fields"]["value"]["Demo.value"],
            {"datatype_id": datatype_hash, "layout_id": layout_hash},
        )
        self.assertIn("mwcom_serializer_abi_info", files["someip/serialization/serializer_abi.cpp"])
        self.assertIn("CreateSerializer_*;", files["someip/serialization/serializer_exports.lds"])
        namespace_close = "}  // namespace score::mw::com::impl::someip::serialization"
        self.assertIn(namespace_close, header)
        self.assertIn(namespace_close, source)
        for path, content in files.items():
            if path.endswith((".h", ".cpp", ".lds")):
                with self.subTest(path=path):
                    self.assertTrue(
                        content.startswith(
                            "/*******************************************************************************\n"
                        )
                    )
                    license_header, body = content.split("*/", 1)
                    self.assertIn("Copyright (c) 2026 Contributors to the Eclipse Foundation", license_header)
                    self.assertIn("SPDX-License-Identifier: Apache-2.0", license_header)
                    self.assertRegex(body, r"^\n\n[^\n]")
                    self.assertRegex(content, r"[^\n]\n\Z")
                    if path.endswith(".h"):
                        self.assertRegex(content, r"\n#endif  // \S+\n\Z")

    @staticmethod
    def _binding(datatype_id, layout_id):
        return {
            "datatype_id": stable_identifier_hash(datatype_id),
            "layout_id": stable_identifier_hash(layout_id),
        }

    def _serializer(self, files, datatype_id, layout_id):
        binding = self._binding(datatype_id, layout_id)
        suffix = f"{binding['datatype_id']}_{binding['layout_id']}"
        header = files[f"someip/serialization/serializers/serializer_{suffix}.h"]
        source = files[f"someip/serialization/serializers/serializer_{suffix}.cpp"]
        self.assertIn(f"class Serializer_{suffix} final", header)
        self.assertEqual(header.count(f"CreateSerializer_{suffix}() noexcept"), 1)
        self.assertEqual(source.count(f"CreateSerializer_{suffix}() noexcept"), 1)
        return header, source

    @staticmethod
    def _serializer_variants(files, datatype_id):
        prefix = f"someip/serialization/serializers/serializer_{stable_identifier_hash(datatype_id)}_"
        return {path for path in files if path.startswith(prefix) and path.endswith(".cpp")}

    @staticmethod
    def _service(datatype, *, name="Deployment", little_endian=False, network=NetworkKind.SOMEIP):
        attribute = Attribute(name=Identifier("value"), data_type=datatype)
        design = InterfaceDefinition(name=Identifier("Demo"), version=Version(), attributes={attribute.name: attribute})
        return ServiceInterface(
            name=Identifier(name),
            design_element=design,
            deployment_binding=(
                CommunicationBinding(protocol=ProtocolKind.ARA_COM, network=network) if network is not None else None
            ),
            attribute_deployment_properties={
                attribute.name: {"SomeIpAttributeEndianess": "le"} if little_endian else {}
            },
        )

    @staticmethod
    def _broadcast_service(broadcast, *, name="Deployment", interface_name="API", little_endian=False):
        design = InterfaceDefinition(
            name=interface_name,
            namespace="example.interfaces",
            version=Version(),
            broadcasts={broadcast.name: broadcast},
        )
        return ServiceInterface(
            name=name,
            namespace="example.deployments",
            design_element=design,
            deployment_binding=CommunicationBinding(protocol=ProtocolKind.ARA_COM, network=NetworkKind.SOMEIP),
            broadcast_deployment_properties={
                broadcast.name: {"SomeIpBroadcastEndianess": "le"} if little_endian else {}
            },
        )

    @staticmethod
    def _method_service(method, *, name="Deployment", interface_name="API", little_endian=False):
        design = InterfaceDefinition(
            name=interface_name,
            namespace="example.interfaces",
            version=Version(),
            methods={method.name: method},
        )
        return ServiceInterface(
            name=name,
            namespace="example.deployments",
            design_element=design,
            deployment_binding=CommunicationBinding(protocol=ProtocolKind.ARA_COM, network=NetworkKind.SOMEIP),
            method_deployment_properties={method.name: {"SomeIpMethodEndianess": "le"} if little_endian else {}},
        )

    def _generate(self, services, datatypes=(), *, configuration=None):
        model = {
            "data_types": {datatype.id: datatype for datatype in datatypes},
            "service_interfaces": {service.id: service for service in services},
        }
        registered = {category: dict(elements) for category, elements in model.items()}
        with tempfile.TemporaryDirectory() as temporary_directory, patch.object(ModelRegistry, "elements", model):
            output_dir = Path(temporary_directory)
            if configuration is None:
                SerializerGenerator().generate(output_dir)
            else:
                attribute = next(iter(services[0].design_element.attributes.values()))
                with patch(
                    "score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator.calculate_interface_layouts",
                    return_value={attribute.id: configuration},
                ):
                    SerializerGenerator().generate(output_dir)
            for category, elements in registered.items():
                self.assertEqual(
                    {identity: ModelRegistry.elements[category][identity] for identity in elements}, elements
                )
            return {
                path.relative_to(output_dir).as_posix(): path.read_text(encoding="utf-8")
                for path in output_dir.rglob("*")
                if path.is_file()
            }

    def test_builtin_and_named_layouts_use_separate_categories(self):
        record = StructDataType(
            name="Payload",
            namespace="example",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        files = self._generate(
            [self._service(PrimitiveDataType.UINT16, name="Native"), self._service(record, name="Named")]
        )
        layout_id = "BigEndian_8_4_4_0_Utf8"
        for path, namespace, datatype_id in (
            ("builtin_datatypes/uint16.h", "builtin_datatypes::type_uint16", "builtin:uint16"),
            ("complex_datatypes/example/Payload.h", "complex_datatypes::example::Payload", "example.Payload"),
        ):
            with self.subTest(datatype_id=datatype_id):
                header_path = f"someip/serialization/layouts/{path}"
                layout = files[header_path]
                self.assertIn(f"namespace someip_layouts::{namespace} {{", layout)
                self.assertEqual(
                    layout.count("constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"), 1
                )
                header, _ = self._serializer(files, datatype_id, layout_id)
                self.assertIn(f'#include "{header_path}"', header)
                self.assertIn(f"SomeIpStrategy{{::someip_layouts::{namespace}::k{layout_id}}}", header)

    def test_broadcast_outputs_generate_an_interface_owned_struct(self):
        broadcast = Broadcast(
            name="changed:first_",
            outputs=[
                DataTypeField(name="value", data_type=PrimitiveDataType.UINT16),
                DataTypeField(name="crc", data_type=PrimitiveDataType.UINT8),
            ],
        )
        service = self._broadcast_service(broadcast, little_endian=True)

        files = self._generate([service])

        header = files["datatype_headers/example/interfaces/API/changed_first_Event.h"]
        self.assertIn("struct changed_first_Event {", header)
        self.assertIn("std::uint16_t value;", header)
        self.assertIn("std::uint8_t crc;", header)
        self.assertLess(header.index(" value;"), header.index(" crc;"))
        self.assertIn(
            "SCORE_STRUCT_VISITABLE(changed_first_Event, value, crc)",
            files["datatype_visitors/example/interfaces/API/changed_first_Event.h"],
        )
        self._serializer(files, "example.interfaces.API.changed_first_Event", "LittleEndian_8_4_4_0_Utf8")
        self.assertEqual(
            json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"],
            {
                "example.deployments.Deployment": {
                    "fields": {},
                    "methods": {},
                    "events": {
                        "changed:first_": {
                            "example.interfaces.API.changed:first_": self._binding(
                                "example.interfaces.API.changed_first_Event", "LittleEndian_8_4_4_0_Utf8"
                            )
                        }
                    },
                }
            },
        )
        self.assertEqual(service.design_element.datatypes, [])
        self.assertEqual(broadcast.name.as_str, "changed:first_")

    def test_method_inputs_and_outputs_generate_separate_interface_owned_structs(self):
        method = Method(
            name="query:first_",
            inputs=[
                DataTypeField(name="number", data_type=PrimitiveDataType.UINT16),
                DataTypeField(name="flags", data_type=PrimitiveDataType.UINT8),
            ],
            outputs=[
                DataTypeField(name="result", data_type=PrimitiveDataType.UINT32),
                DataTypeField(name="accepted", data_type=PrimitiveDataType.UINT8),
            ],
        )
        service = self._method_service(method, little_endian=True)

        files = self._generate([service])

        for suffix, fields in (
            ("Request", ("number", "flags")),
            ("Response", ("result", "accepted")),
        ):
            name = f"query_first_Method{suffix}"
            header = files[f"datatype_headers/example/interfaces/API/{name}.h"]
            self.assertIn(f"struct {name} {{", header)
            self.assertLess(header.index(f" {fields[0]};"), header.index(f" {fields[1]};"))
            self.assertIn(
                f"SCORE_STRUCT_VISITABLE({name}, {', '.join(fields)})",
                files[f"datatype_visitors/example/interfaces/API/{name}.h"],
            )
            self._serializer(files, f"example.interfaces.API.{name}", "LittleEndian_8_4_4_0_Utf8")
        self.assertEqual(
            json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"],
            {
                "example.deployments.Deployment": {
                    "fields": {},
                    "events": {},
                    "methods": {
                        "query:first_": {
                            "example.interfaces.API.query:first_": {
                                direction: self._binding(
                                    f"example.interfaces.API.query_first_Method{suffix}", "LittleEndian_8_4_4_0_Utf8"
                                )
                                for direction, suffix in (("request", "Request"), ("response", "Response"))
                            }
                        }
                    },
                }
            },
        )
        self.assertEqual(service.design_element.datatypes, [])
        self.assertEqual(method.name.as_str, "query:first_")

    def test_method_error_declarations_are_preserved_without_generating_error_payloads(self):
        errors = EnumDataType(
            name="Errors",
            source_kind=DataTypeSource.FRANCA,
            values=[EnumValue(name="Busy", value=33)],
        )
        method = Method(
            name="query",
            inputs=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
            outputs=[DataTypeField(name="result", data_type=PrimitiveDataType.UINT8)],
            error_return_codes=errors,
            error_description="Business failures",
        )
        service = self._method_service(method)
        before = method.model_dump()

        files = self._generate([service], [errors])

        binding = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"][
            "example.deployments.Deployment"
        ]["methods"]["query"]["example.interfaces.API.query"]
        self.assertEqual(set(binding), {"request", "response"})
        self.assertNotIn("datatype_headers/Errors.h", files)
        for suffix in ("Request", "Response"):
            self._serializer(files, f"example.interfaces.API.query_Method{suffix}", "BigEndian_8_4_4_0_Utf8")
        self.assertEqual(sum(path.endswith(".cpp") for path in files), 3)
        self.assertIs(method.error_return_codes, errors)
        self.assertEqual(method.model_dump(), before)

    def test_method_directions_only_generate_nonempty_payloads(self):
        nested = StructDataType(
            name="Payload",
            namespace="example.types",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        empty = StructDataType(name="Empty", namespace="example.types", source_kind=DataTypeSource.FRANCA)
        for input_type, output_type in (
            (None, None),
            (PrimitiveDataType.UINT16, None),
            (None, PrimitiveDataType.UINT8),
            (nested, nested),
            (empty, None),
        ):
            with self.subTest(input_type=input_type, output_type=output_type):
                method = Method(
                    name="query",
                    inputs=[] if input_type is None else [DataTypeField(name="value", data_type=input_type)],
                    outputs=[] if output_type is None else [DataTypeField(name="value", data_type=output_type)],
                )
                files = self._generate([self._method_service(method)])
                binding = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"][
                    "example.deployments.Deployment"
                ]["methods"]["query"]["example.interfaces.API.query"]
                self.assertEqual(set(binding), {"request", "response"})
                for direction, suffix, datatype in (
                    ("request", "Request", input_type),
                    ("response", "Response", output_type),
                ):
                    name = f"query_Method{suffix}"
                    datatype_id = f"example.interfaces.API.{name}"
                    if datatype is None:
                        self.assertIsNone(binding[direction])
                        self.assertNotIn(f"datatype_headers/example/interfaces/API/{name}.h", files)
                        self.assertNotIn(f"datatype_visitors/example/interfaces/API/{name}.h", files)
                        self.assertNotIn(
                            f"someip/serialization/layouts/complex_datatypes/example/interfaces/API/{name}.h", files
                        )
                        self.assertEqual(self._serializer_variants(files, datatype_id), set())
                        continue
                    self.assertEqual(binding[direction], self._binding(datatype_id, "BigEndian_8_4_4_0_Utf8"))
                    self._serializer(files, datatype_id, "BigEndian_8_4_4_0_Utf8")
                    self.assertIn(f"struct {name} {{", files[f"datatype_headers/example/interfaces/API/{name}.h"])
                    visitor = files[f"datatype_visitors/example/interfaces/API/{name}.h"]
                    self.assertIn(f"SCORE_STRUCT_VISITABLE({name}, value)", visitor)
                    layout = files[f"someip/serialization/layouts/complex_datatypes/example/interfaces/API/{name}.h"]
                    self.assertIn("Fields, 1U", layout)
                    if datatype is nested:
                        self.assertIn('"datatype_visitors/example/types/Payload.h"', visitor)
                if input_type is None and output_type is None:
                    self.assertEqual(
                        set(files),
                        {
                            "someip/serialization/serializer_abi.cpp",
                            "someip/serialization/serializer_exports.lds",
                            "someip/serialization/member_layouts.json",
                        },
                    )

    def test_report_preserves_empty_members_alongside_nonempty_payloads(self):
        method = Method(name="query", inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)])
        service = self._method_service(method)
        ping = Method(name="ping")
        notify = Method(name="notify", fire_and_forget=True)
        service.design_element.methods.update({ping.name: ping, notify.name: notify})
        service.method_deployment_properties.update({ping.name: {}, notify.name: {}})
        broadcast = Broadcast(name="changed")
        service.design_element.broadcasts[broadcast.name] = broadcast
        service.broadcast_deployment_properties[broadcast.name] = {}
        attribute = Attribute(name="value", data_type=PrimitiveDataType.UINT8)
        service.design_element.attributes[attribute.name] = attribute
        service.attribute_deployment_properties[attribute.name] = {}
        files = self._generate([service])
        self.assertEqual(
            json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"],
            {
                "example.deployments.Deployment": {
                    "fields": {
                        "value": {
                            "example.interfaces.API.value": self._binding("builtin:uint8", "BigEndian_8_4_4_0_Utf8")
                        }
                    },
                    "methods": {
                        "query": {
                            "example.interfaces.API.query": {
                                "request": self._binding(
                                    "example.interfaces.API.query_MethodRequest", "BigEndian_8_4_4_0_Utf8"
                                ),
                                "response": None,
                            }
                        },
                        "ping": {"example.interfaces.API.ping": {"request": None, "response": None}},
                        "notify": {"example.interfaces.API.notify": {"request": None}},
                    },
                    "events": {"changed": {"example.interfaces.API.changed": None}},
                }
            },
        )
        self.assertEqual(sum(path.endswith(".cpp") for path in files), 3)

    def test_report_requires_ids_for_nonempty_method_directions(self):
        method = Method(
            name="query",
            inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
            outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
        )
        service = self._method_service(method)
        layouts = [(service, {method.id: ElementLayout.intern()})]
        for identifiers in ({}, {method.id: {"request": "Request"}}, {method.id: {"response": "Response"}}):
            with self.subTest(identifiers=identifiers), self.assertRaises(KeyError):
                LayoutJsonRenderer().render(layouts, identifiers)

    def test_fire_and_forget_only_generates_nonempty_request_payloads(self):
        for inputs, description in (
            ([DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)], ""),
            ([], "No application errors"),
        ):
            with self.subTest(has_inputs=bool(inputs), description=description):
                method = Method(name="send", inputs=inputs, fire_and_forget=True, error_description=description)
                files = self._generate([self._method_service(method)])
                request_id = "example.interfaces.API.send_MethodRequest"
                if inputs:
                    self.assertIn("datatype_headers/example/interfaces/API/send_MethodRequest.h", files)
                    self._serializer(files, request_id, "BigEndian_8_4_4_0_Utf8")
                else:
                    self.assertNotIn("datatype_headers/example/interfaces/API/send_MethodRequest.h", files)
                    self.assertEqual(self._serializer_variants(files, request_id), set())
                self.assertFalse(any("_MethodResponse" in path for path in files))
                self.assertEqual(sum(path.endswith(".cpp") for path in files), 2 if inputs else 1)
                binding = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"][
                    "example.deployments.Deployment"
                ]["methods"]["send"]["example.interfaces.API.send"]
                self.assertEqual(
                    binding,
                    {"request": self._binding(request_id, "BigEndian_8_4_4_0_Utf8") if inputs else None},
                )

    def test_fire_and_forget_rejects_outputs_and_error_declarations(self):
        errors = EnumDataType(name="Errors", source_kind=DataTypeSource.FRANCA)
        output = DataTypeField(name="result", data_type=PrimitiveDataType.UINT8)
        for outputs, error, detail in (
            ([output], None, "have outputs"),
            ([], errors, "declare errors"),
            ([output], errors, "have outputs"),
        ):
            with self.subTest(outputs=bool(outputs), error=error is not None):
                method = Method(name="send", outputs=outputs, error_return_codes=error, fire_and_forget=True)
                service = self._method_service(method)
                with self.assertRaisesRegex(ValueError, f"Deployment.send: fire-and-forget methods cannot {detail}"):
                    self._generate([service])

    def test_method_payload_names_only_conflict_with_reachable_exact_names(self):
        for suffix in ("Request", "Response"):
            for location in ("model", "interface", "input", "output", "case_distinct_input", "error"):
                with self.subTest(suffix=suffix, location=location):
                    name = f"{'Query' if location == 'case_distinct_input' else 'query'}_Method{suffix}"
                    datatype_class = EnumDataType if location == "error" else StructDataType
                    existing = datatype_class(
                        name=name, namespace="example.interfaces.API", source_kind=DataTypeSource.FRANCA
                    )
                    method = Method(
                        name="query",
                        inputs=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
                        outputs=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
                    )
                    service = self._method_service(method)
                    declared = []
                    if location == "model":
                        declared.append(existing)
                    elif location == "interface":
                        service.design_element.datatypes.append(existing)
                    elif location == "error":
                        method.error_return_codes = existing
                    else:
                        wrapper = StructDataType(
                            name="Wrapper",
                            source_kind=DataTypeSource.FRANCA,
                            fields=[DataTypeField(name="nested", data_type=existing)],
                        )
                        arguments = method.outputs if location == "output" else method.inputs
                        arguments.append(DataTypeField(name="value", data_type=wrapper))
                    if location in ("input", "output"):
                        with self.assertRaisesRegex(ValueError, f"Type name conflict: .*query_Method{suffix}"):
                            self._generate([service], declared)
                    else:
                        files = self._generate([service], declared)
                        self.assertIn(f"datatype_headers/example/interfaces/API/query_Method{suffix}.h", files)
                        if location == "case_distinct_input":
                            self.assertIn(f"datatype_headers/example/interfaces/API/{name}.h", files)

    def test_method_selector_normalization_preserves_case_and_rejects_collisions(self):
        for other_name in ("query_first", "Query:first", "query:first_", "query_first_"):
            with self.subTest(other_name=other_name):
                method = Method(
                    name="query:first",
                    inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                    outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                )
                other = Method(name=other_name, inputs=method.inputs, outputs=method.outputs)
                service = self._method_service(method)
                service.design_element.methods[other.name] = other
                service.method_deployment_properties[other.name] = {}
                if other_name == "Query:first":
                    files = self._generate([service])
                    for stem in ("query_first", "Query_first"):
                        for suffix in ("Request", "Response"):
                            self.assertIn(f"datatype_headers/example/interfaces/API/{stem}_Method{suffix}.h", files)
                else:
                    with self.assertRaisesRegex(ValueError, "Type name conflict: .*query_first_MethodRequest"):
                        self._generate([service])

    def test_method_payload_types_are_shared_across_deployments_with_distinct_layouts(self):
        method = Method(
            name="query",
            inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
            outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
        )
        first = self._method_service(method, name="First")
        services = [first]
        for name, properties in (("Second", {"SomeIpMethodEndianess": "le"}), ("Third", {})):
            services.append(
                ServiceInterface(
                    name=name,
                    namespace="example.deployments",
                    design_element=first.design_element,
                    deployment_binding=first.deployment_binding,
                    method_deployment_properties={method.name: properties},
                )
            )
        previous = None
        for ordered in (services, list(reversed(services))):
            with (
                patch.object(SerializerCollector, "collect", return_value=iter(ordered)),
                patch.object(DatatypeUtils, "build_type_registry", wraps=DatatypeUtils.build_type_registry) as build,
                patch(
                    "score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator.calculate_interface_layouts",
                    wraps=calculate_interface_layouts,
                ) as calculate,
            ):
                files = self._generate(ordered)
                build.assert_called_once()
                roots = build.call_args.args[0]
                self.assertEqual(len(roots), 2)
                self.assertEqual(
                    {datatype.fully_qualified_name for datatype in roots},
                    {"example.interfaces.API.query_MethodRequest", "example.interfaces.API.query_MethodResponse"},
                )
                self.assertEqual([call.args[0] for call in calculate.call_args_list], ordered)
            report = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"]
            for direction, suffix in (("request", "Request"), ("response", "Response")):
                name = f"query_Method{suffix}"
                self.assertEqual(len(self._serializer_variants(files, f"example.interfaces.API.{name}")), 2)
                layout = files[f"someip/serialization/layouts/complex_datatypes/example/interfaces/API/{name}.h"]
                self.assertEqual(
                    layout.count("constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"), 2
                )
                for deployment, byte_order in (
                    ("First", "BigEndian"),
                    ("Second", "LittleEndian"),
                    ("Third", "BigEndian"),
                ):
                    self._serializer(files, f"example.interfaces.API.{name}", f"{byte_order}_8_4_4_0_Utf8")
                    self.assertEqual(
                        report[f"example.deployments.{deployment}"]["methods"]["query"]["example.interfaces.API.query"][
                            direction
                        ],
                        self._binding(f"example.interfaces.API.{name}", f"{byte_order}_8_4_4_0_Utf8"),
                    )
            if previous is not None:
                self.assertEqual(files, previous)
            previous = files

    def test_method_payload_names_are_scoped_to_their_interface(self):
        services = [
            self._method_service(
                Method(
                    name="query",
                    inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                    outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                ),
                name=name,
                interface_name=name,
                little_endian=name == "Second",
            )
            for name in ("First", "Second")
        ]
        files = self._generate(services)
        report = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"]
        for name, byte_order in (("First", "BigEndian"), ("Second", "LittleEndian")):
            for suffix in ("Request", "Response"):
                self.assertIn(f"datatype_headers/example/interfaces/{name}/query_Method{suffix}.h", files)
                datatype_id = f"example.interfaces.{name}.query_Method{suffix}"
                self.assertEqual(len(self._serializer_variants(files, datatype_id)), 1)
                self._serializer(files, datatype_id, f"{byte_order}_8_4_4_0_Utf8")
                self.assertEqual(
                    report[f"example.deployments.{name}"]["methods"]["query"][f"example.interfaces.{name}.query"][
                        suffix.lower()
                    ],
                    self._binding(datatype_id, f"{byte_order}_8_4_4_0_Utf8"),
                )

    def test_method_directions_share_array_and_string_configuration(self):
        inline = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16)
        method = Method(
            name="query",
            inputs=[
                DataTypeField(
                    name="items",
                    data_type=inline,
                    deployment_properties={
                        "SomeIpArrayMinLength": 0,
                        "SomeIpArrayMaxLength": 3,
                        "SomeIpArrayLengthWidth": 1,
                    },
                )
            ],
            outputs=[
                DataTypeField(
                    name="text",
                    data_type=PrimitiveDataType.STRING,
                    deployment_properties={"SomeIpStringEncoding": "utf8", "SomeIpStringLengthWidth": 2},
                )
            ],
        )
        service = self._method_service(method, little_endian=True)
        service.method_deployment_properties[method.name].update(
            {
                "inputs#arguments": {"items": dict(method.inputs[0].deployment_properties)},
                "outputs#arguments": {"text": dict(method.outputs[0].deployment_properties)},
            }
        )
        before = method.model_dump()
        files = self._generate([service])
        for suffix in ("Request", "Response"):
            self._serializer(files, f"example.interfaces.API.query_Method{suffix}", "LittleEndian_8_1_2_0_Utf8")
        self.assertIn(
            "score::cpp::static_vector<std::uint16_t, 3>",
            files["datatype_headers/example/interfaces/API/query_MethodRequest.h"],
        )
        self.assertIn(
            "kLittleEndian, 8U, 2U, nullptr",
            files["someip/serialization/layouts/complex_datatypes/example/interfaces/API/query_MethodResponse.h"],
        )
        self.assertEqual(method.model_dump(), before)

    def test_unsupported_method_payload_reports_direction_and_argument(self):
        method = Method(
            name="query",
            outputs=[
                DataTypeField(
                    name="text",
                    data_type=PrimitiveDataType.STRING,
                    deployment_properties={"SomeIpStringEncoding": "utf16be", "SomeIpStringLengthWidth": 4},
                )
            ],
        )
        service = self._method_service(method)
        service.method_deployment_properties[method.name]["outputs#arguments"] = {
            "text": dict(method.outputs[0].deployment_properties)
        }
        with self.assertRaisesRegex(ValueError, "Deployment.query.response.text: Utf16 string serialization"):
            self._generate([service])

    def test_broadcasts_only_generate_nonempty_payloads(self):
        nested = StructDataType(
            name="Payload",
            namespace="example.types",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        for datatype in (None, PrimitiveDataType.UINT16, nested):
            with self.subTest(datatype=datatype):
                outputs = [] if datatype is None else [DataTypeField(name="value", data_type=datatype)]
                broadcast = Broadcast(name="changed", outputs=outputs)
                service = self._broadcast_service(broadcast)
                files = self._generate([service])
                binding = json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"][
                    "example.deployments.Deployment"
                ]["events"]["changed"]["example.interfaces.API.changed"]
                if not outputs:
                    self.assertIsNone(binding)
                    self.assertEqual(
                        set(files),
                        {
                            "someip/serialization/serializer_abi.cpp",
                            "someip/serialization/serializer_exports.lds",
                            "someip/serialization/member_layouts.json",
                        },
                    )
                    continue
                datatype_id = "example.interfaces.API.changed_Event"
                self.assertEqual(binding, self._binding(datatype_id, "BigEndian_8_4_4_0_Utf8"))
                self._serializer(files, datatype_id, "BigEndian_8_4_4_0_Utf8")
                header = files["datatype_headers/example/interfaces/API/changed_Event.h"]
                visitor = files["datatype_visitors/example/interfaces/API/changed_Event.h"]
                layout = files["someip/serialization/layouts/complex_datatypes/example/interfaces/API/changed_Event.h"]
                self.assertIn("struct changed_Event {", header)
                self.assertIn("SCORE_STRUCT_VISITABLE(changed_Event, value)", visitor)
                self.assertIn(" value;", header)
                self.assertIn("Fields, 1U", layout)
                if datatype is nested:
                    self.assertIn("::example::types::Payload", header)
                    self.assertIn('"datatype_visitors/example/types/Payload.h"', visitor)

    def test_single_inline_array_broadcast_preserves_output_deployment(self):
        child = StructDataType(
            name="Child",
            namespace="example.types",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        for element, width in (
            (PrimitiveDataType.UINT16, 1),
            (PrimitiveDataType.UINT16, 2),
            (PrimitiveDataType.UINT16, 4),
            (child, 2),
        ):
            with self.subTest(element=element, width=width):
                inline = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=element)
                properties = {
                    "SomeIpArrayMinLength": 0,
                    "SomeIpArrayMaxLength": 3,
                    "SomeIpArrayLengthWidth": width,
                }
                output = DataTypeField(name="items", data_type=inline, deployment_properties=dict(properties))
                broadcast = Broadcast(name="changed", outputs=[output])
                service = self._broadcast_service(broadcast)
                service.broadcast_deployment_properties[broadcast.name]["outputs#arguments"] = {
                    "items": dict(properties)
                }

                files = self._generate([service])

                element_type = "::example::types::Child" if element is child else "std::uint16_t"
                element_layout = (
                    "complex_datatypes::example::types::Child" if element is child else "builtin_datatypes::type_uint16"
                )
                expected_width = 4 if element is child else width
                self.assertIn(
                    f"score::cpp::static_vector<{element_type}, 3>",
                    files["datatype_headers/example/interfaces/API/changed_Event.h"],
                )
                self.assertIn(
                    f"kBigEndian, 8U, {expected_width}U, &::someip_layouts::{element_layout}::",
                    files["someip/serialization/layouts/complex_datatypes/example/interfaces/API/changed_Event.h"],
                )
                if element is child:
                    self.assertIn(
                        '"datatype_visitors/example/types/Child.h"',
                        files["datatype_visitors/example/interfaces/API/changed_Event.h"],
                    )
                self.assertIs(broadcast.outputs[0], output)
                self.assertIs(output.data_type, inline)
                self.assertEqual(output.deployment_properties, properties)
                self.assertIsNone(inline.dimension_max)

    def test_broadcast_type_is_shared_across_deployments_and_attributes(self):
        child = StructDataType(
            name="Payload",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        broadcast = Broadcast(name="changed", outputs=[DataTypeField(name="value", data_type=child)])
        first = self._broadcast_service(broadcast, name="First")
        attribute = Attribute(name="value", data_type=child)
        first.design_element.attributes[attribute.name] = attribute
        first.attribute_deployment_properties[attribute.name] = {}
        second = ServiceInterface(
            name="Second",
            namespace="example.deployments",
            design_element=first.design_element,
            deployment_binding=first.deployment_binding,
            attribute_deployment_properties={attribute.name: {}},
            broadcast_deployment_properties={broadcast.name: {"SomeIpBroadcastEndianess": "le"}},
        )
        third = ServiceInterface(
            name="Third",
            namespace="example.deployments",
            design_element=first.design_element,
            deployment_binding=first.deployment_binding,
            attribute_deployment_properties={attribute.name: {}},
            broadcast_deployment_properties={broadcast.name: {}},
        )
        previous = None
        for services in ([first, second, third], [third, second, first]):
            with (
                patch.object(SerializerCollector, "collect", return_value=iter(services)),
                patch.object(DatatypeUtils, "build_type_registry", wraps=DatatypeUtils.build_type_registry) as build,
            ):
                files = self._generate(services)
                build.assert_called_once()
                self.assertEqual(len(build.call_args.args[0]), 2)
            self.assertEqual(len(self._serializer_variants(files, "example.interfaces.API.changed_Event")), 2)
            self.assertEqual(len(self._serializer_variants(files, "Payload")), 1)
            self._serializer(files, "Payload", "BigEndian_8_4_4_0_Utf8")
            for byte_order in ("BigEndian", "LittleEndian"):
                self._serializer(files, "example.interfaces.API.changed_Event", f"{byte_order}_8_4_4_0_Utf8")
            self.assertEqual(
                files["someip/serialization/layouts/complex_datatypes/example/interfaces/API/changed_Event.h"].count(
                    "constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"
                ),
                2,
            )
            self.assertEqual(
                json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"],
                {
                    f"example.deployments.{name}": {
                        "fields": {
                            "value": {
                                "example.interfaces.API.value": self._binding("Payload", "BigEndian_8_4_4_0_Utf8")
                            }
                        },
                        "methods": {},
                        "events": {
                            "changed": {
                                "example.interfaces.API.changed": self._binding(
                                    "example.interfaces.API.changed_Event", f"{byte_order}_8_4_4_0_Utf8"
                                )
                            }
                        },
                    }
                    for name, byte_order in (("First", "BigEndian"), ("Second", "LittleEndian"), ("Third", "BigEndian"))
                },
            )
            if previous is not None:
                self.assertEqual(files, previous)
            previous = files

    def test_broadcast_names_are_scoped_to_their_interface(self):
        services = [
            self._broadcast_service(
                Broadcast(name="changed", outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT8)]),
                name=interface_name,
                interface_name=interface_name,
            )
            for interface_name in ("First", "Second")
        ]
        files = self._generate(services)
        for interface_name in ("First", "Second"):
            self.assertIn(f"datatype_headers/example/interfaces/{interface_name}/changed_Event.h", files)
            self._serializer(files, f"example.interfaces.{interface_name}.changed_Event", "BigEndian_8_4_4_0_Utf8")

    def test_broadcast_payload_names_only_conflict_with_reachable_exact_names(self):
        for location in ("model", "interface", "attribute_dependency", "broadcast_dependency", "case_distinct"):
            with self.subTest(location=location):
                existing = StructDataType(
                    name="Changed_Event" if location == "case_distinct" else "changed_Event",
                    namespace="example.interfaces.API",
                    source_kind=DataTypeSource.FRANCA,
                )
                broadcast = Broadcast(
                    name="changed", outputs=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)]
                )
                service = self._broadcast_service(broadcast)
                declared = []
                if location == "model":
                    declared.append(existing)
                elif location == "interface":
                    service.design_element.datatypes.append(existing)
                else:
                    wrapper = StructDataType(
                        name="Wrapper",
                        source_kind=DataTypeSource.FRANCA,
                        fields=[DataTypeField(name="nested", data_type=existing)],
                    )
                    if location == "attribute_dependency":
                        attribute = Attribute(name="value", data_type=wrapper)
                        service.design_element.attributes[attribute.name] = attribute
                        service.attribute_deployment_properties[attribute.name] = {}
                    else:
                        broadcast.outputs.append(DataTypeField(name="value", data_type=wrapper))
                if location in ("attribute_dependency", "broadcast_dependency"):
                    with self.assertRaisesRegex(ValueError, "Type name conflict: .*changed_Event"):
                        self._generate([service], declared)
                else:
                    files = self._generate([service], declared)
                    self.assertIn("datatype_headers/example/interfaces/API/changed_Event.h", files)
                    if location == "case_distinct":
                        self.assertIn("datatype_headers/example/interfaces/API/Changed_Event.h", files)

    def test_broadcast_selector_normalization_preserves_case_and_rejects_collisions(self):
        for other_name in ("changed_first", "Changed:first", "changed:first_", "changed_first_"):
            with self.subTest(other_name=other_name):
                first = Broadcast(
                    name="changed:first", outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)]
                )
                second = Broadcast(name=other_name, outputs=first.outputs)
                service = self._broadcast_service(first)
                service.design_element.broadcasts[second.name] = second
                service.broadcast_deployment_properties[second.name] = {}
                if other_name == "Changed:first":
                    files = self._generate([service])
                    for stem in ("changed_first", "Changed_first"):
                        self.assertIn(f"datatype_headers/example/interfaces/API/{stem}_Event.h", files)
                else:
                    with self.assertRaisesRegex(ValueError, "Type name conflict: .*changed_first_Event"):
                        self._generate([service])

    def test_nested_layouts_reuse_lowered_inheritance_order_and_configuration(self):
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        base = StructDataType(
            name="Base",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="inherited", data_type=child)],
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            extends=base,
            fields=[DataTypeField(name="local", data_type=PrimitiveDataType.UINT32)],
        )
        service = self._service(record, little_endian=True)

        files = self._generate([service], [record])
        content = files["someip/serialization/layouts/complex_datatypes/Record.h"]

        header, source = self._serializer(files, "Record", "LittleEndian_8_4_4_0_Utf8")
        self.assertIn("GetMaxSize<::Record>", source)
        self.assertIn('#include "datatype_visitors/Record.h"', header)
        self.assertNotIn("datatype_visitors/Base.h", header)
        self.assertNotIn("datatype_headers/Base.h", files)
        self.assertNotIn("datatype_visitors/Base.h", files)
        self.assertIn("datatype_headers/Child.h", files)
        self.assertIn("datatype_visitors/Child.h", files)
        self.assertIn('#include "someip/serialization/layouts/complex_datatypes/Child.h"', content)
        self.assertIn("kLittleEndian, 8U, 0U, nullptr},", content)
        self.assertIn(
            "kLittleEndian, 8U, 0U, &::someip_layouts::complex_datatypes::Child::kLittleEndian_8_4_4_0_Utf8}", content
        )
        self.assertIn("namespace someip_layouts::complex_datatypes::Record {", content)
        self.assertIn(
            "namespace someip_layouts::complex_datatypes::Child {",
            files["someip/serialization/layouts/complex_datatypes/Child.h"],
        )
        self.assertIn(
            "SomeIpLayout kLittleEndian_8_4_4_0_Utf8", files["someip/serialization/layouts/complex_datatypes/Child.h"]
        )
        self.assertIn("kLittleEndian_8_4_4_0_Utf8Fields, 2U", content)
        self.assertIn(
            "// datatype_id: Record\n// layout_id: LittleEndian_8_4_4_0_Utf8\n"
            "constexpr ::score::mw::com::impl::someip::serialization::ElementLayout",
            content,
        )
        self.assertIn(
            "};\n\nconstexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout kLittleEndian_8_4_4_0_Utf8",
            content,
        )
        self.assertIn(
            "// datatype_id: Child\n// layout_id: LittleEndian_8_4_4_0_Utf8",
            files["someip/serialization/layouts/complex_datatypes/Child.h"],
        )
        self.assertEqual(content.count("constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"), 1)
        self.assertNotIn("someip/serialization/layouts/builtin_datatypes/uint16.h", files)
        self.assertNotIn("someip/serialization/layouts/builtin_datatypes/uint32.h", files)
        self.assertNotIn("FallbackLayout", content)

    def test_shared_registry_upgrades_base_output_across_services_in_either_order(self):
        base = StructDataType(
            name="Base",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        derived = StructDataType(name="Derived", source_kind=DataTypeSource.FRANCA, extends=base)
        base_service = self._service(base, name="BaseDeployment")
        derived_service = self._service(derived, name="DerivedDeployment")
        for services in ([derived_service, base_service], [base_service, derived_service]):
            with (
                self.subTest(order=[service.name for service in services]),
                patch.object(DatatypeUtils, "build_type_registry", wraps=DatatypeUtils.build_type_registry) as build,
            ):
                files = self._generate(services)
                build.assert_called_once()
                self.assertIn("datatype_headers/Base.h", files)
                self.assertEqual(files["datatype_visitors/Base.h"].count("SCORE_STRUCT_VISITABLE(Base, number)"), 1)
                self.assertIn("datatype_headers/Derived.h", files)
                self.assertNotIn("datatype_visitors/Base.h", files["datatype_visitors/Derived.h"])

    def test_struct_alias_serializer_includes_the_underlying_struct_visitor(self):
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
        )
        alias = TypedefDataType(name="Alias", source_kind=DataTypeSource.FRANCA, data_type=record)
        files = self._generate([self._service(alias)], [alias])
        header, source = self._serializer(files, "Alias", "BigEndian_8_4_4_0_Utf8")
        self.assertIn('#include "datatype_headers/Alias.h"', header)
        self.assertIn('#include "datatype_visitors/Record.h"', header)
        self.assertNotIn("datatype_visitors/Alias.h", header)
        self.assertIn("GetMaxSize<::Alias>", source)

    def test_layouts_and_serializers_reuse_type_and_configuration(self):
        record = StructDataType(
            name="Record",
            namespace="example.serialization",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        for datatype, datatype_id, cpp_type, path, namespace in (
            (
                PrimitiveDataType.UINT32,
                "builtin:uint32",
                "std::uint32_t",
                "builtin_datatypes/uint32.h",
                "builtin_datatypes::type_uint32",
            ),
            (
                record,
                "example.serialization.Record",
                "::example::serialization::Record",
                "complex_datatypes/example/serialization/Record.h",
                "complex_datatypes::example::serialization::Record",
            ),
        ):
            with self.subTest(datatype_id=datatype_id):
                services = [
                    self._service(datatype, name=name, little_endian=name == "Little")
                    for name in ("Big", "Little", "Reuse")
                ]
                files = self._generate(services)
                header_path = f"someip/serialization/layouts/{path}"
                layout = files[header_path]
                reference = files["someip/serialization/layout_configs.h"]
                self.assertEqual(
                    layout.count("constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"), 2
                )
                self.assertEqual(len(self._serializer_variants(files, datatype_id)), 2)
                self.assertEqual(reference.count("inline constexpr ElementLayout kLayout_"), 2)
                self.assertEqual(layout.count(f"// datatype_id: {datatype_id}"), 2)
                self.assertIn(f"namespace someip_layouts::{namespace} {{", layout)
                for byte_order in ("BigEndian", "LittleEndian"):
                    layout_id = f"{byte_order}_8_4_4_0_Utf8"
                    header, source = self._serializer(files, datatype_id, layout_id)
                    self.assertIn(f'#include "{header_path}"', header)
                    self.assertIn(f"GetMaxSize<{cpp_type}>(::someip_layouts::{namespace}::k{layout_id})", source)
                    self.assertEqual(
                        layout.count(f"// datatype_id: {datatype_id}\n// layout_id: {layout_id}\n"),
                        1,
                    )
                    self.assertEqual(reference.count(f'{{"{layout_id}", &kLayout_'), 1)
                    self.assertIn(f"SomeIpLayout k{layout_id}", layout)
                    self.assertIn(f"SomeIpStrategy{{::someip_layouts::{namespace}::k{layout_id}}}", header)
                    for service in services:
                        self.assertNotIn(str(service.id), source)
                self.assertEqual(
                    json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"],
                    {
                        name: {
                            "fields": {
                                "value": {"Demo.value": self._binding(datatype_id, f"{byte_order}_8_4_4_0_Utf8")}
                            },
                            "methods": {},
                            "events": {},
                        }
                        for name, byte_order in (
                            ("Big", "BigEndian"),
                            ("Little", "LittleEndian"),
                            ("Reuse", "BigEndian"),
                        )
                    },
                )
                other = self._service(PrimitiveDataType.UINT8, name="Other")
                reordered = self._generate([other, services[1], services[0], services[2]])
                for byte_order in ("BigEndian", "LittleEndian"):
                    header, _ = self._serializer(reordered, datatype_id, f"{byte_order}_8_4_4_0_Utf8")
                    self.assertIn(
                        f"SomeIpStrategy{{::someip_layouts::{namespace}::k{byte_order}_8_4_4_0_Utf8}}",
                        header,
                    )

    def test_typedef_uses_actual_cpp_alias_and_reuses_underlying_layout(self):
        for datatype, name, datatype_id, cpp_type, include, filename in (
            (PrimitiveDataType.UINT16, "Count", "builtin:uint16", "std::uint16_t", "cstdint", "uint16.h"),
            (
                PrimitiveDataType.STRING,
                "Text",
                "builtin:string",
                "score::cpp::pmr::string",
                "score/string.hpp",
                "string.h",
            ),
        ):
            with self.subTest(datatype=datatype):
                alias = TypedefDataType(name=name, source_kind=DataTypeSource.FRANCA, data_type=datatype)
                files = self._generate([self._service(alias), self._service(datatype, name="Native")], [alias])
                header, source = self._serializer(files, name, "BigEndian_8_4_4_0_Utf8")
                native_header, native_source = self._serializer(files, datatype_id, "BigEndian_8_4_4_0_Utf8")
                layout_path = f"someip/serialization/layouts/builtin_datatypes/{filename}"
                layout = files[layout_path]
                alias_header = files[f"datatype_headers/{name}.h"]
                self.assertIn(f"using {name} = {cpp_type};", alias_header)
                self.assertIn(f"#include <{include}>", alias_header)
                self.assertIn(f'#include "datatype_headers/{name}.h"', header)
                for serializer_header in (header, native_header):
                    self.assertEqual(serializer_header.count(f'#include "{layout_path}"'), 1)
                self.assertIn(f"GetMaxSize<::{name}>", source)
                self.assertIn(f"GetMaxSize<{cpp_type}>", native_source)
                self.assertEqual(
                    layout.count("constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"), 1
                )
                self.assertNotIn(f"someip/serialization/layouts/complex_datatypes/{name}.h", files)

    def test_string_roots_use_pmr_and_the_configured_length_field_width(self):
        for width in (1, 2, 4):
            with self.subTest(width=width):
                service = self._service(PrimitiveDataType.STRING)
                service.attribute_deployment_properties[Identifier("value")].update(
                    {"SomeIpStringEncoding": "utf8", "SomeIpStringLengthWidth": width}
                )
                files = self._generate([service])
                header, source = self._serializer(files, "builtin:string", f"BigEndian_8_4_{width}_0_Utf8")
                layout = files["someip/serialization/layouts/builtin_datatypes/string.h"]
                self.assertIn("#include <score/string.hpp>", header)
                self.assertIn("GetMaxSize<score::cpp::pmr::string>", source)
                self.assertIn(f"kBigEndian, 8U, {width}U, nullptr", layout)
                self.assertFalse(any(path.startswith("datatype_headers/") for path in files))

    def test_nested_string_members_use_string_width_without_changing_scalar_or_struct_widths(self):
        alias = TypedefDataType(name="Text", source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.STRING)
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="text", data_type=alias)],
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="number", data_type=PrimitiveDataType.UINT16),
                DataTypeField(name="text", data_type=PrimitiveDataType.STRING),
                DataTypeField(name="child", data_type=child),
            ],
        )
        files = self._generate(
            [self._service(record)],
            configuration=ElementLayout.intern(string_length_field_bytes=2),
        )
        layout = files["someip/serialization/layouts/complex_datatypes/Record.h"]
        self.assertIn("kBigEndian, 8U, 0U, nullptr", layout)
        self.assertIn("kBigEndian, 8U, 2U, nullptr", layout)
        self.assertIn("kBigEndian, 8U, 0U, &::someip_layouts::complex_datatypes::Child::", layout)
        self.assertIn("kBigEndian, 8U, 2U, nullptr", files["someip/serialization/layouts/complex_datatypes/Child.h"])
        self.assertIn("score::cpp::pmr::string text;", files["datatype_headers/Record.h"])
        self.assertNotIn("someip/serialization/layouts/builtin_datatypes/string.h", files)

    def test_unsupported_string_width_reports_context_and_supported_widths(self):
        for width in (0, 3):
            with (
                self.subTest(width=width),
                self.assertRaisesRegex(
                    ValueError,
                    f"Deployment.value: string serialization with length field width {width} "
                    "is not supported yet; supported widths are 1, 2, 4",
                ),
            ):
                self._generate(
                    [self._service(PrimitiveDataType.STRING)],
                    configuration=ElementLayout.intern(string_length_field_bytes=width),
                )

    def test_nested_unsupported_string_configuration_reports_service_and_member_path(self):
        alias = TypedefDataType(name="Text", source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.STRING)
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="text", data_type=alias)],
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="child", data_type=child)],
        )

        configurations = (
            (ElementLayout.intern(string_encoding=StringEncoding.UTF16), "Utf16 string serialization"),
            (ElementLayout.intern(string_length_field_bytes=0), "string serialization with length field width 0"),
        )
        for configuration, detail in configurations:
            with (
                self.subTest(configuration=configuration.layout_id),
                self.assertRaisesRegex(ValueError, f"Deployment.value.child.text: {detail} is not supported yet"),
            ):
                self._generate([self._service(record)], [record], configuration=configuration)

    def test_registry_uses_payload_roots_without_scanning_unrelated_datatypes(self):
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        unrelated = ModelElement()
        files = self._generate([self._service(record)], [unrelated])
        self.assertIn("datatype_headers/Record.h", files)
        self.assertIn("datatype_visitors/Record.h", files)
        self.assertEqual(
            {path for path in files if path.startswith("datatype_headers/")},
            {"datatype_headers/Record.h"},
        )

    def test_nonzero_struct_prefix_is_rejected(self):
        record = StructDataType(name="Record", source_kind=DataTypeSource.FRANCA)

        with self.assertRaisesRegex(ValueError, "Deployment.value: nonzero struct length"):
            self._generate(
                [self._service(record)], [record], configuration=ElementLayout.intern(struct_length_field_bytes=2)
            )

    def test_reference_reports_preserve_namespaces_and_reuse_calculated_layouts(self):
        first = self._service(PrimitiveDataType.UINT16)
        first.namespace = QualifiedName((Identifier("first"),))
        second = self._service(PrimitiveDataType.UINT32, little_endian=True)
        second.namespace = QualifiedName((Identifier("second"),))
        second.design_element.namespace = QualifiedName((Identifier("design"),))
        with patch(
            "score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator.calculate_interface_layouts",
            wraps=calculate_interface_layouts,
        ) as calculate:
            files = self._generate([first, second])
            self.assertEqual(calculate.call_count, 2)
        report = files["someip/serialization/member_layouts.json"]
        self.assertEqual(
            json.loads(report),
            {
                "service_interfaces": {
                    "first.Deployment": {
                        "fields": {"value": {"Demo.value": self._binding("builtin:uint16", "BigEndian_8_4_4_0_Utf8")}},
                        "methods": {},
                        "events": {},
                    },
                    "second.Deployment": {
                        "fields": {
                            "value": {"design.Demo.value": self._binding("builtin:uint32", "LittleEndian_8_4_4_0_Utf8")}
                        },
                        "methods": {},
                        "events": {},
                    },
                },
            },
        )
        reference = files["someip/serialization/layout_configs.h"]
        self.assertIn("namespace score::ecu_model::someip::layout {", reference)
        self.assertIn("FindLayout(", reference)
        self.assertIn("kLayout_BigEndian_8_4_4_0_Utf8", reference)
        self.assertIn("kLayout_LittleEndian_8_4_4_0_Utf8", reference)
        self.assertLess(reference.index("kLayout_BigEndian"), reference.index("kLayout_LittleEndian"))
        for datatype_id, layout_id in (
            ("builtin:uint16", "BigEndian_8_4_4_0_Utf8"),
            ("builtin:uint32", "LittleEndian_8_4_4_0_Utf8"),
        ):
            header, _ = self._serializer(files, datatype_id, layout_id)
            self.assertNotIn("layout_configs.h", header)
        reversed_files = self._generate([second, first])
        self.assertEqual(report, reversed_files["someip/serialization/member_layouts.json"])
        self.assertEqual(reference, reversed_files["someip/serialization/layout_configs.h"])

    def test_full_configuration_is_preserved_in_runtime_and_reference_layouts(self):
        configuration = ElementLayout.intern(
            byte_order=ByteOrder.LITTLE_ENDIAN,
            alignment_bits=128,
            vector_length_field_bytes=2,
            string_length_field_bytes=1,
            struct_length_field_bytes=2,
            string_encoding=StringEncoding.UTF16,
        )
        files = self._generate([self._service(PrimitiveDataType.UINT16)], configuration=configuration)
        runtime = files["someip/serialization/layouts/builtin_datatypes/uint16.h"]
        self.assertIn("LittleEndian_128_2_1_2_Utf16", runtime)
        self.assertIn("kLittleEndian, 128U, 0U, nullptr", runtime)
        reference = files["someip/serialization/layout_configs.h"]
        self.assertIn("kLayout_LittleEndian_128_2_1_2_Utf16", reference)
        self.assertIn(
            "ByteOrder::kLittleEndian,\n    128U,\n    2U,\n    1U,\n    2U,\n    StringEncoding::kUtf16,",
            reference,
        )
        self.assertIn(f'{{"{configuration.layout_id}", &kLayout_{configuration.layout_id}}}', reference)

    def test_empty_model_generates_library_support_files(self):
        files = self._generate([])
        self.assertEqual(
            set(files),
            {
                "someip/serialization/serializer_abi.cpp",
                "someip/serialization/serializer_exports.lds",
                "someip/serialization/member_layouts.json",
            },
        )
        self.assertEqual(json.loads(files["someip/serialization/member_layouts.json"]), {"service_interfaces": {}})
        content = files["someip/serialization/serializer_abi.cpp"]
        self.assertIn("mwcom_serializer_abi_info", content)
        self.assertIn("MakeSerializerAbiInfo()", content)
        self.assertIn("DestroySerializer(", content)
        self.assertEqual(
            files["someip/serialization/serializer_exports.lds"].split("*/", 1)[1].strip(),
            "{\n"
            "  global:\n"
            "    mwcom_serializer_abi_info;\n"
            "    CreateSerializer_*;\n"
            "    DestroySerializer;\n"
            "  local:\n"
            "    *;\n"
            "};",
        )

    def test_collector_selects_concrete_deployments_from_the_service_section_only(self):
        first = self._service(PrimitiveDataType.UINT8, name="First")
        second = self._service(PrimitiveDataType.UINT8, name="Second")
        second.deployment_binding = CommunicationBinding(protocol=ProtocolKind.MW_COM, network=NetworkKind.SOMEIP)
        ipc = self._service(PrimitiveDataType.UINT8, name="Ipc", network=NetworkKind.IPC)
        unbound = self._service(PrimitiveDataType.UINT8, name="Unbound", network=None)
        unrelated = ModelElement()
        model = {
            "data_types": {unrelated.id: unrelated},
            "service_interfaces": {service.id: service for service in (first, ipc, unbound, second)},
        }

        for registry, expected in (
            (model, (first, second)),
            ({"data_types": {first.id: first}}, ()),
            ({"data_types": {first.id: first}, "service_interfaces": {}}, ()),
        ):
            with self.subTest(expected=expected), patch.object(ModelRegistry, "elements", registry):
                self.assertEqual(SerializerCollector.collect(), expected)

    def test_non_someip_services_do_not_participate_in_generation(self):
        someip = self._service(PrimitiveDataType.UINT16)
        unsupported = UnionDataType(
            name="Ignored",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
        )
        ipc = self._service(unsupported, name="Ipc", network=NetworkKind.IPC)
        unbound = self._service(unsupported, name="Unbound", network=None)
        self.assertEqual(self._generate([ipc, someip, unbound]), self._generate([someip]))
        self.assertEqual(self._generate([ipc, unbound]), self._generate([]))

    def test_synthesized_payloads_remain_registered(self):
        service = self._method_service(
            Method(
                name="query",
                inputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
                outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)],
            )
        )
        broadcast = Broadcast(name="changed", outputs=[DataTypeField(name="value", data_type=PrimitiveDataType.UINT16)])
        service.design_element.broadcasts[broadcast.name] = broadcast
        service.broadcast_deployment_properties[broadcast.name] = {}
        array = ArrayDataType(
            is_inline=True,
            source_kind=DataTypeSource.FRANCA,
            data_type=PrimitiveDataType.UINT16,
            dimension_min=0,
            dimension_max=3,
        )
        attribute = Attribute(name="samples", data_type=array)
        service.design_element.attributes[attribute.name] = attribute
        service.attribute_deployment_properties[attribute.name] = {}
        for include_datatypes in (False, True):
            model = {"service_interfaces": {service.id: service}}
            if include_datatypes:
                model["data_types"] = {}
            with (
                self.subTest(include_datatypes=include_datatypes),
                tempfile.TemporaryDirectory() as temporary_directory,
                patch.object(ModelRegistry, "elements", model),
            ):
                SerializerGenerator().generate(Path(temporary_directory))
                self.assertEqual(ModelRegistry.get_all_service_interfaces(), {service.id: service})
                datatypes = ModelRegistry.get_all_datatypes()
                self.assertEqual(len(datatypes), 4)
                self.assertTrue(all(identity == datatype.id for identity, datatype in datatypes.items()))
                self.assertEqual(
                    {datatype.fully_qualified_name: type(datatype) for datatype in datatypes.values()},
                    {
                        "example.interfaces.API.query_MethodRequest": StructDataType,
                        "example.interfaces.API.query_MethodResponse": StructDataType,
                        "example.interfaces.API.changed_Event": StructDataType,
                        "example.interfaces.API.samples_FieldArray": ArrayDataType,
                    },
                )

    def test_union_members_are_not_silently_encoded_as_structs(self):
        union = UnionDataType(
            name="Choice",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        record = StructDataType(
            name="ChoiceRecord",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="member", data_type=union)],
        )
        with self.assertRaisesRegex(ValueError, "Deployment.value.member: UnionDataType"):
            self._generate([self._service(record)], [record])

    def test_nested_references_are_recorded_during_layout_construction(self):
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        array = ArrayDataType(
            name="Samples",
            source_kind=DataTypeSource.FRANCA,
            data_type=PrimitiveDataType.UINT32,
            dimension_min=0,
            dimension_max=3,
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="child", data_type=child),
                DataTypeField(name="samples", data_type=array),
            ],
        )
        registry = DatatypeUtils.build_type_registry([record], lambda header: None, emit_base_headers=False)
        builder = _LayoutBuilder(registry)
        configuration = ElementLayout.intern(vector_length_field_bytes=2)
        child_node = builder.build(child, configuration, "Deployment.child")[1]
        self.assertEqual(builder.referenced_nodes, set())
        array_node = builder.build(array, configuration, "Deployment.samples")[1]
        self.assertEqual(
            builder.referenced_nodes, {("someip_layouts::builtin_datatypes::type_uint32", array_node.name)}
        )
        root = builder.build(record, configuration, "Deployment.value")[1]
        expected = {
            (child_node.namespace, child_node.name),
            ("someip_layouts::builtin_datatypes::type_uint32", root.name),
        }
        self.assertEqual(builder.referenced_nodes, expected)
        self.assertIs(builder.build(record, configuration, "Deployment.value")[1], root)
        self.assertEqual(builder.referenced_nodes, expected)

    def test_array_roots_and_aliases_use_explicit_scalar_layouts(self):
        for minimum in (0, 7):
            for width in (1, 2, 4):
                array = ArrayDataType(
                    name="Samples",
                    source_kind=DataTypeSource.FRANCA,
                    data_type=PrimitiveDataType.UINT16,
                    dimension_min=minimum,
                    dimension_max=7,
                    deployment_properties={"SomeIpArrayLengthWidth": width},
                )
                alias = TypedefDataType(name="Values", source_kind=DataTypeSource.FRANCA, data_type=array)
                for payload in (array, alias):
                    with self.subTest(minimum=minimum, width=width, payload=payload.name.as_str):
                        files = self._generate([self._service(payload, little_endian=True)])
                        layout = files["someip/serialization/layouts/complex_datatypes/Samples.h"]
                        self.assertIn(
                            "score::cpp::static_vector<std::uint16_t, 7>", files["datatype_headers/Samples.h"]
                        )
                        self.assertIn(
                            f"kLittleEndian, 8U, {width}U, &::someip_layouts::builtin_datatypes::type_uint16::", layout
                        )
                        self.assertIn(
                            "kLittleEndian, 8U, 0U, nullptr",
                            files["someip/serialization/layouts/builtin_datatypes/uint16.h"],
                        )
                        self._serializer(files, payload.name.as_str, f"LittleEndian_8_{width}_4_0_Utf8")
                        self.assertNotIn("someip/serialization/layouts/complex_datatypes/Values.h", files)

    def test_inline_array_members_preserve_field_capacity_and_element_visitor(self):
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        inline = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=child)
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(
                    name="items",
                    data_type=inline,
                    deployment_properties={"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 3},
                )
            ],
        )
        files = self._generate([self._service(record)], configuration=ElementLayout.intern(vector_length_field_bytes=2))
        self.assertIn("score::cpp::static_vector<::Child, 3>", files["datatype_headers/Record.h"])
        self.assertIn(
            "kBigEndian, 8U, 2U, &::someip_layouts::complex_datatypes::Child::",
            files["someip/serialization/layouts/complex_datatypes/Record.h"],
        )
        self.assertIn('"datatype_visitors/Child.h"', files["datatype_visitors/Record.h"])

    def test_array_configuration_errors_only_apply_to_reachable_arrays(self):
        array = ArrayDataType(
            name="Samples",
            source_kind=DataTypeSource.FRANCA,
            data_type=PrimitiveDataType.UINT16,
            dimension_min=0,
            dimension_max=7,
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="samples", data_type=array)],
        )
        for width in (0, 3):
            with self.subTest(width=width):
                array.deployment_properties["SomeIpArrayLengthWidth"] = width
                self._generate([self._service(PrimitiveDataType.UINT16)], [array])
                with self.assertRaisesRegex(
                    ValueError,
                    f"Deployment.value.samples: array serialization with length field width {width} "
                    "is not supported yet; supported widths are 1, 2, 4",
                ):
                    self._generate([self._service(record)])

    def test_inline_attribute_array_roots_generate_interface_owned_named_arrays(self):
        array = ArrayDataType(
            is_inline=True,
            source_kind=DataTypeSource.FRANCA,
            data_type=PrimitiveDataType.UINT16,
        )
        service = self._service(array)
        attribute = next(iter(service.design_element.attributes.values()))
        properties = {
            "SomeIpArrayMinLength": 0,
            "SomeIpArrayMaxLength": 3,
            "SomeIpArrayLengthWidth": 2,
        }
        service.attribute_deployment_properties[attribute.name].update(properties)

        with patch(
            "score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator.calculate_interface_layouts",
            wraps=calculate_interface_layouts,
        ) as calculate:
            files = self._generate([service])

        calculate.assert_called_once_with(service)
        self.assertIn(
            "using value_FieldArray = score::cpp::static_vector<std::uint16_t, 3>",
            files["datatype_headers/Demo/value_FieldArray.h"],
        )
        self._serializer(files, "Demo.value_FieldArray", "BigEndian_8_4_4_0_Utf8")
        self.assertIn(
            "kBigEndian, 8U, 4U, &::someip_layouts::builtin_datatypes::type_uint16::",
            files["someip/serialization/layouts/complex_datatypes/Demo/value_FieldArray.h"],
        )
        self.assertNotIn("datatype_visitors/Demo/value_FieldArray.h", files)
        report = json.loads(files["someip/serialization/member_layouts.json"])
        self.assertEqual(
            report["service_interfaces"]["Deployment"]["fields"]["value"],
            {"Demo.value": self._binding("Demo.value_FieldArray", "BigEndian_8_4_4_0_Utf8")},
        )
        self.assertIs(attribute.data_type, array)
        self.assertIsNone(array.name)
        self.assertTrue(array.is_inline)
        self.assertIsNone(array.dimension_max)
        self.assertEqual(array.deployment_properties, {})
        self.assertEqual(service.attribute_deployment_properties[attribute.name], properties)

    def test_inline_attribute_arrays_preserve_explicit_dimensions(self):
        for minimum, maximum in ((0, 7), (7, 7), (0, 0)):
            with self.subTest(minimum=minimum, maximum=maximum):
                array = ArrayDataType(
                    is_inline=True,
                    source_kind=DataTypeSource.FRANCA,
                    data_type=PrimitiveDataType.UINT16,
                    dimension_min=minimum,
                    dimension_max=maximum,
                )
                service = self._service(array)
                attribute = next(iter(service.design_element.attributes.values()))
                service.attribute_deployment_properties[attribute.name].update(
                    {"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 3}
                )
                files = self._generate([service])
                self.assertIn(
                    f"using value_FieldArray = score::cpp::static_vector<std::uint16_t, {maximum}>",
                    files["datatype_headers/Demo/value_FieldArray.h"],
                )
                self.assertEqual((array.dimension_min, array.dimension_max), (minimum, maximum))

    def test_inline_attribute_array_types_are_shared_across_deployments(self):
        array = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16)
        first = self._service(array, name="First")
        attribute = next(iter(first.design_element.attributes.values()))
        first.attribute_deployment_properties[attribute.name].update(
            {"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 3, "SomeIpArrayLengthWidth": 2}
        )
        second = ServiceInterface(
            name="Second",
            design_element=first.design_element,
            deployment_binding=first.deployment_binding,
            attribute_deployment_properties={
                attribute.name: {
                    **first.attribute_deployment_properties[attribute.name],
                    "SomeIpAttributeEndianess": "le",
                }
            },
        )
        previous = None
        for services in ([first, second], [second, first]):
            with patch.object(DatatypeUtils, "build_type_registry", wraps=DatatypeUtils.build_type_registry) as build:
                files = self._generate(services)
                build.assert_called_once()
            self.assertEqual(len(self._serializer_variants(files, "Demo.value_FieldArray")), 2)
            for byte_order in ("BigEndian", "LittleEndian"):
                self._serializer(files, "Demo.value_FieldArray", f"{byte_order}_8_4_4_0_Utf8")
            self.assertEqual(
                files["someip/serialization/layouts/complex_datatypes/Demo/value_FieldArray.h"].count(
                    "constexpr ::score::mw::com::impl::someip::serialization::SomeIpLayout"
                ),
                2,
            )
            self.assertEqual(
                len(json.loads(files["someip/serialization/member_layouts.json"])["service_interfaces"]), 2
            )
            if previous is not None:
                for path in (
                    "datatype_headers/Demo/value_FieldArray.h",
                    "someip/serialization/member_layouts.json",
                    "someip/serialization/layout_configs.h",
                ):
                    self.assertEqual(files[path], previous[path])
            previous = files

    def test_shared_inline_attribute_arrays_keep_namespaces_and_per_attribute_capacity(self):
        array = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16)
        services = []
        for interface_name in ("First", "Second"):
            service = self._service(array, name=interface_name)
            service.design_element.name = Identifier(interface_name)
            service.design_element.namespace = QualifiedName((Identifier("example"), Identifier("interfaces")))
            extra = Attribute(name="other", data_type=array)
            service.design_element.attributes[extra.name] = extra
            for name, capacity in ((Identifier("value"), 3), (extra.name, 5)):
                service.attribute_deployment_properties[name] = {
                    "SomeIpArrayMinLength": 0,
                    "SomeIpArrayMaxLength": capacity,
                }
            services.append(service)
        files = self._generate(services)
        for interface_name in ("First", "Second"):
            for name, capacity in (("value", 3), ("other", 5)):
                self.assertIn(
                    f"using {name}_FieldArray = score::cpp::static_vector<std::uint16_t, {capacity}>",
                    files[f"datatype_headers/example/interfaces/{interface_name}/{name}_FieldArray.h"],
                )
                self._serializer(
                    files, f"example.interfaces.{interface_name}.{name}_FieldArray", "BigEndian_8_4_4_0_Utf8"
                )
        self.assertIsNone(array.dimension_max)
        self.assertEqual(array.deployment_properties, {})

    def test_inline_attribute_array_names_only_conflict_with_reachable_exact_names(self):
        for location in ("model", "interface", "reachable", "case_distinct", "other_attribute", "trailing_underscore"):
            with self.subTest(location=location):
                array = ArrayDataType(
                    is_inline=True,
                    source_kind=DataTypeSource.FRANCA,
                    data_type=PrimitiveDataType.UINT16,
                    dimension_min=0,
                    dimension_max=3,
                )
                service = self._service(array)
                existing = StructDataType(
                    name="Value_FieldArray" if location == "case_distinct" else "value_FieldArray",
                    namespace="Demo",
                    source_kind=DataTypeSource.FRANCA,
                )
                declared = []
                if location == "model":
                    declared.append(existing)
                elif location == "interface":
                    service.design_element.datatypes.append(existing)
                else:
                    extra = Attribute(
                        name={"other_attribute": "Value", "trailing_underscore": "value_"}.get(location, "other"),
                        data_type=(array if location in ("other_attribute", "trailing_underscore") else existing),
                    )
                    service.design_element.attributes[extra.name] = extra
                    service.attribute_deployment_properties[extra.name] = {}
                if location in ("reachable", "trailing_underscore"):
                    with self.assertRaisesRegex(ValueError, "Type name conflict: .*value_FieldArray"):
                        self._generate([service], declared)
                else:
                    files = self._generate([service], declared)
                    self.assertIn("datatype_headers/Demo/value_FieldArray.h", files)
                    if location in ("case_distinct", "other_attribute"):
                        self.assertIn("datatype_headers/Demo/Value_FieldArray.h", files)

    def test_inline_attribute_struct_arrays_preserve_original_layout_and_element_visitor(self):
        child = StructDataType(
            name="Child",
            namespace="example.types",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        array = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=child)
        service = self._service(array)
        attribute = next(iter(service.design_element.attributes.values()))
        service.attribute_deployment_properties[attribute.name].update(
            {"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 3, "SomeIpArrayLengthWidth": 2}
        )
        files = self._generate([service])
        self.assertIn(
            "score::cpp::static_vector<::example::types::Child, 3>", files["datatype_headers/Demo/value_FieldArray.h"]
        )
        self.assertIn(
            "kBigEndian, 8U, 4U, &::someip_layouts::complex_datatypes::example::types::Child::",
            files["someip/serialization/layouts/complex_datatypes/Demo/value_FieldArray.h"],
        )
        header, _ = self._serializer(files, "Demo.value_FieldArray", "BigEndian_8_4_4_0_Utf8")
        self.assertIn('"datatype_visitors/example/types/Child.h"', header)
        self.assertNotIn("datatype_visitors/Demo/value_FieldArray.h", files)

    def test_shared_inline_arrays_keep_per_field_capacity_through_inheritance(self):
        inline = ArrayDataType(is_inline=True, source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16)
        base = StructDataType(
            name="Base",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(
                    name="small",
                    data_type=inline,
                    deployment_properties={"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 3},
                )
            ],
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            extends=base,
            fields=[
                DataTypeField(
                    name="large",
                    data_type=inline,
                    deployment_properties={"SomeIpArrayMinLength": 0, "SomeIpArrayMaxLength": 5},
                )
            ],
        )
        configuration = ElementLayout.intern(vector_length_field_bytes=2)
        files = self._generate([self._service(record)], configuration=configuration)
        content = files["datatype_headers/Record.h"]
        self.assertIn("score::cpp::static_vector<std::uint16_t, 5> large;", content)
        self.assertIn("score::cpp::static_vector<std::uint16_t, 3> small;", content)
        self.assertEqual(
            files["someip/serialization/layouts/complex_datatypes/Record.h"].count(
                "kBigEndian, 8U, 2U, &::someip_layouts::builtin_datatypes::type_uint16::"
            ),
            2,
        )
        self.assertNotIn("datatype_headers/Base.h", files)
        record.fields[0].deployment_properties.update({"SomeIpArrayMinLength": 2, "SomeIpArrayMaxLength": 2})
        files = self._generate([self._service(record)], configuration=configuration)
        self.assertIn(
            "score::cpp::static_vector<std::uint16_t, 2> large;",
            files["datatype_headers/Record.h"],
        )
        self.assertIn(
            "score::cpp::static_vector<std::uint16_t, 3> small;",
            files["datatype_headers/Record.h"],
        )
        self.assertEqual(
            files["someip/serialization/layouts/complex_datatypes/Record.h"].count(
                "kBigEndian, 8U, 2U, &::someip_layouts::builtin_datatypes::type_uint16::"
            ),
            2,
        )

    def test_array_string_elements_use_independent_prefix_and_concrete_serializers(self):
        text = TypedefDataType(name="Text", source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.STRING)
        array = ArrayDataType(
            name="Texts",
            source_kind=DataTypeSource.FRANCA,
            data_type=text,
            dimension_min=0,
            dimension_max=2,
        )
        configuration = ElementLayout.intern(vector_length_field_bytes=2, string_length_field_bytes=1)
        for minimum in (0, 2):
            with self.subTest(minimum=minimum):
                array.dimension_min = minimum
                files = self._generate([self._service(array)], configuration=configuration)
                self.assertIn(
                    "kBigEndian, 8U, 2U, &::someip_layouts::builtin_datatypes::type_string::",
                    files["someip/serialization/layouts/complex_datatypes/Texts.h"],
                )
                self.assertIn(
                    "kBigEndian, 8U, 1U, nullptr", files["someip/serialization/layouts/builtin_datatypes/string.h"]
                )
                _, source = self._serializer(files, "Texts", "BigEndian_8_2_1_0_Utf8")
                self.assertIn("GetMaxSize<::Texts>", source)

    def test_unsupported_array_element_diagnostic_identifies_element_path(self):
        union = UnionDataType(
            name="Choice",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        array = ArrayDataType(
            name="Choices", source_kind=DataTypeSource.FRANCA, data_type=union, dimension_min=0, dimension_max=2
        )
        with self.assertRaisesRegex(
            ValueError, r"Deployment.value\[\]: UnionDataType serialization is not supported yet"
        ):
            self._generate([self._service(array)])


if __name__ == "__main__":
    unittest.main()
