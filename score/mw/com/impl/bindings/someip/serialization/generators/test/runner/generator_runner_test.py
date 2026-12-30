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

"""Tests for trusted-pickle loading and generator dispatch."""

import json
import os
import pickle
import subprocess
import sys
import tempfile
import unittest
from itertools import product
from pathlib import Path
from unittest.mock import patch

from score.ecu_model.common.version import Version
from score.ecu_model.communication.binding import CommunicationBinding, NetworkKind, ProtocolKind
from score.ecu_model.communication.service_interface import Attribute, InterfaceDefinition, ServiceInterface
from score.ecu_model.data_types.common import DataTypeSource
from score.ecu_model.data_types.composite import DataTypeField
from score.ecu_model.data_types.identifier import Identifier
from score.ecu_model.data_types.primitives import PrimitiveDataType
from score.ecu_model.data_types.struct import StructDataType
from score.ecu_model.model import ModelRegistry
from score.mw.com.impl.bindings.someip.serialization.generators.src import generator_runner


class GeneratorRunnerTest(unittest.TestCase):
    """Exercise dispatch through the runner's public interface."""

    def setUp(self):
        """Isolate the model objects created by the test fixtures."""
        ModelRegistry.elements.clear()
        self.addCleanup(ModelRegistry.elements.clear)

    def test_interface_serializers_emit_only_required_headers_and_visitors(self):
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        record = StructDataType(
            name="Record",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="child", data_type=child)],
        )
        unused = StructDataType(name="Unused", source_kind=DataTypeSource.FRANCA)
        attribute = Attribute(name=Identifier("sample"), data_type=record)
        design = InterfaceDefinition(name=Identifier("Demo"), version=Version(), attributes={attribute.name: attribute})
        service = ServiceInterface(
            name=Identifier("Deployment"),
            design_element=design,
            deployment_binding=CommunicationBinding(protocol=ProtocolKind.ARA_COM, network=NetworkKind.SOMEIP),
            attribute_deployment_properties={attribute.name: {}},
        )
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            model = root / "model.pkl"
            model.write_bytes(
                pickle.dumps(
                    {
                        "data_types": {record.id: record, unused.id: unused},
                        "service_interfaces": {service.id: service},
                    }
                )
            )
            output = root / "interface_serializers"
            generator_runner.GeneratorRunner().run(model, output, submodule="interface_serializers")
            for header in (output / "datatype_headers").rglob("*.h"):
                content = header.read_text(encoding="utf-8")
                self.assertNotIn("SCORE_STRUCT_VISITABLE", content)
                self.assertNotIn("visitor/", content)
            visitor = (output / "datatype_visitors/Record.h").read_text(encoding="utf-8")
            self.assertIn('#include "datatype_headers/Record.h"', visitor)
            self.assertIn('#include "datatype_visitors/Child.h"', visitor)
            self.assertIn("SCORE_STRUCT_VISITABLE(Record, child)", visitor)
            self.assertFalse((output / "datatype_headers/Unused.h").exists())

    def test_mode_invokes_one_entry_point_and_loads_model_once(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            element = StructDataType(name="Shared", source_kind=DataTypeSource.FRANCA)
            model = {"data_types": {element.id: element}, "service_interfaces": {}}
            payload = pickle.dumps(model)
            input_path.write_bytes(payload)
            output_dir = Path(temporary_directory) / "nested" / "out"
            for submodule, validate_model in product(("interface_serializers", "datatypes"), (False, True)):
                with (
                    self.subTest(submodule=submodule, validate_model=validate_model),
                    patch.object(generator_runner, "DatatypeGenerator") as datatype,
                    patch.object(generator_runner, "SerializerGenerator") as serializer,
                    patch.object(ModelRegistry, "deserialize", wraps=ModelRegistry.deserialize) as deserialize,
                ):
                    generator_runner.GeneratorRunner().run(
                        input_path, output_dir, validate_model=validate_model, submodule=submodule
                    )
                    selected, other = (datatype, serializer) if submodule == "datatypes" else (serializer, datatype)
                    selected.assert_called_once_with()
                    selected.return_value.generate.assert_called_once_with(output_dir)
                    other.assert_not_called()
                    deserialize.assert_called_once_with(payload, validate_model=validate_model)
                    self.assertEqual(ModelRegistry.elements, model)

    def test_datatypes_mode_emits_all_types_without_visitors_or_serializers(self):
        base = StructDataType(name="Base", source_kind=DataTypeSource.FRANCA)
        record = StructDataType(name="Record", source_kind=DataTypeSource.FRANCA, extends=base)
        unused = StructDataType(name="Unused", source_kind=DataTypeSource.FRANCA)
        with tempfile.TemporaryDirectory() as temporary_directory:
            root = Path(temporary_directory)
            model = root / "model.pkl"
            model.write_bytes(pickle.dumps({"data_types": {record.id: record, unused.id: unused}}))
            output = root / "out"
            generator_runner.GeneratorRunner().run(model, output, submodule="datatypes")
            self.assertEqual(
                sorted(path.name for path in (output / "datatype_headers").glob("*.h")),
                ["Base.h", "Record.h", "Unused.h"],
            )
            self.assertFalse((output / "datatype_visitors").exists())
            self.assertFalse((output / "someip").exists())

    def test_each_invocation_creates_fresh_generator_instances(self):
        """Generator state does not leak between runner invocations."""
        instances = []

        class RecordingGenerator:
            def __init__(self):
                instances.append(self)

            def generate(self, output_dir):
                pass

        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(pickle.dumps({"data_types": {}, "service_interfaces": {}}))
            output_dir = Path(temporary_directory) / "out"
            with (
                patch.object(generator_runner, "DatatypeGenerator", RecordingGenerator),
                patch.object(generator_runner, "SerializerGenerator", RecordingGenerator),
            ):
                runner = generator_runner.GeneratorRunner()
                runner.run(input_path, output_dir)
                runner.run(input_path, output_dir)

            self.assertEqual(len(instances), 2)
            self.assertIsNot(instances[0], instances[1])

    def test_generation_failure_preserves_cause_and_selected_generator_context(self):
        """Each failed generator preserves its cause without invoking the other entry."""
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(pickle.dumps({"data_types": {}, "service_interfaces": {}}))
            output_dir = Path(temporary_directory) / "out"
            for submodule, selected_name, other_name in (
                ("datatypes", "DatatypeGenerator", "SerializerGenerator"),
                ("interface_serializers", "SerializerGenerator", "DatatypeGenerator"),
            ):
                failure = ValueError("invalid generator input")
                with (
                    self.subTest(submodule=submodule),
                    patch.object(getattr(generator_runner, selected_name), "generate", side_effect=failure) as generate,
                    patch.object(generator_runner, other_name) as other,
                ):
                    with self.assertRaisesRegex(RuntimeError, selected_name + " generation failed") as raised:
                        generator_runner.GeneratorRunner().run(input_path, output_dir, submodule=submodule)
                    self.assertIs(raised.exception.__cause__, failure)
                    generate.assert_called_once_with(output_dir)
                    other.assert_not_called()

    def test_loading_failure_prevents_constructing_generators(self):
        """Missing files and corrupt pickles never reach a generator."""
        instances = []

        class UnexpectedGenerator:
            def __init__(self):
                instances.append(self)

            def generate(self, output_dir):
                pass

        scenarios = (
            ("missing", None, FileNotFoundError),
            ("corrupt", b"not a pickle", pickle.UnpicklingError),
        )
        for name, contents, error_type in scenarios:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temporary_directory:
                input_path = Path(temporary_directory) / "model.pkl"
                if contents is not None:
                    input_path.write_bytes(contents)
                output_dir = Path(temporary_directory) / "out"
                with (
                    patch.object(generator_runner, "DatatypeGenerator", UnexpectedGenerator),
                    patch.object(generator_runner, "SerializerGenerator", UnexpectedGenerator),
                    self.assertRaises(error_type),
                ):
                    generator_runner.GeneratorRunner().run(input_path, output_dir, submodule="datatypes")
                self.assertFalse(output_dir.exists())

        self.assertEqual(instances, [])

    def test_empty_registration_creates_output_root(self):
        """An empty registry produces the library support files and an empty member report."""
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(pickle.dumps({}))
            output_dir = Path(temporary_directory) / "out"
            generator_runner.GeneratorRunner().run(input_path, output_dir)
            self.assertEqual(
                {path.relative_to(output_dir).as_posix() for path in output_dir.rglob("*") if path.is_file()},
                {
                    "someip/serialization/serializer_abi.cpp",
                    "someip/serialization/serializer_exports.lds",
                    "someip/serialization/member_layouts.json",
                },
            )
            self.assertEqual(
                json.loads((output_dir / "someip/serialization/member_layouts.json").read_text(encoding="utf-8")),
                {"service_interfaces": {}},
            )

    def test_main_passes_parsed_paths_to_runner(self):
        """The CLI forwards paths, registry validation and the selected entry point."""
        for submodule, validate_model in product((None, "interface_serializers", "datatypes"), (False, True)):
            with self.subTest(submodule=submodule, validate_model=validate_model):
                arguments = ["generator_runner", "--input", "model.pkl", "--output-dir", "generated"]
                if submodule is not None:
                    arguments.extend(("--submodule", submodule))
                if validate_model:
                    arguments.append("--validate-model")
                with patch.object(sys, "argv", arguments), patch.object(generator_runner.GeneratorRunner, "run") as run:
                    generator_runner.main()

                run.assert_called_once_with(
                    Path("model.pkl"),
                    Path("generated"),
                    validate_model=validate_model,
                    submodule=submodule or "interface_serializers",
                )

    def test_invalid_cli_mode_is_rejected_before_loading_or_writing(self):
        arguments = ["generator_runner", "--input", "missing.pkl", "--output-dir", "out", "--submodule", "all"]
        with (
            patch.object(sys, "argv", arguments),
            patch.object(sys, "stderr"),
            patch.object(generator_runner.GeneratorRunner, "run") as run,
            self.assertRaises(SystemExit) as raised,
        ):
            generator_runner.main()
        self.assertEqual(raised.exception.code, 2)
        run.assert_not_called()

    def test_macro_selects_defaults_and_preserves_explicit_modes(self):
        runfiles_root = Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"]
        package_dir = runfiles_root / "score/mw/com/impl/bindings/someip/serialization/generators/test/runner"
        cases = (
            ("design_only_automatic", True),
            ("design_only_explicit", True),
            ("regular_automatic", False),
            ("regular_datatypes", True),
            ("regular_interface_serializers", False),
        )
        for target, datatype_only in cases:
            with self.subTest(target=target):
                artifacts = package_dir / (target + "_out")
                if datatype_only:
                    self.assertTrue(tuple((artifacts / "datatype_headers").rglob("Payload.h")))
                    self.assertTrue(tuple((artifacts / "datatype_headers").rglob("Unused.h")))
                    self.assertFalse((artifacts / "someip").exists())
                else:
                    self.assertTrue((artifacts / "someip/serialization/serializer_abi.cpp").is_file())
                    self.assertFalse(tuple((artifacts / "datatype_headers").rglob("Unused.h")))
                    report = json.loads(
                        (artifacts / "someip/serialization/member_layouts.json").read_text(encoding="utf-8")
                    )
                    binding = report["service_interfaces"]["test.generators.API"]["fields"]["sample"][
                        "test.generators.API.sample"
                    ]
                    self.assertRegex(binding["datatype_id"], r"^[0-9a-f]{32}$")
                    self.assertRegex(binding["layout_id"], r"^[0-9a-f]{32}$")
                    suffix = binding["datatype_id"] + "_" + binding["layout_id"]
                    self.assertTrue((artifacts / f"someip/serialization/serializers/serializer_{suffix}.cpp").is_file())

    def test_deployment_only_reuses_design_model_and_matches_complete_inputs(self):
        runfiles_root = Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"]
        package_dir = runfiles_root / "score/mw/com/impl/bindings/someip/serialization/generators/test/runner"
        complete = package_dir / "regular_automatic_out"
        deployment = package_dir / "deployment_only_out"
        complete_files = {
            path.relative_to(complete).as_posix(): path.read_bytes() for path in complete.rglob("*") if path.is_file()
        }
        deployment_files = {
            path.relative_to(deployment).as_posix(): path.read_bytes()
            for path in deployment.rglob("*")
            if path.is_file()
        }
        self.assertTrue(complete_files)
        self.assertEqual(deployment_files, complete_files)

    def test_cli_returns_nonzero_when_pickle_loading_fails(self):
        """An uncaught loading error fails the generator process."""
        executable = (
            Path(os.environ["TEST_SRCDIR"])
            / os.environ["TEST_WORKSPACE"]
            / "score/mw/com/impl/bindings/someip/serialization/generators/generator_runner"
        )
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(b"not a pickle")
            output_dir = Path(temporary_directory) / "out"
            result = subprocess.run(
                [
                    str(executable),
                    "--input",
                    str(input_path),
                    "--output-dir",
                    str(output_dir),
                ],
                capture_output=True,
                text=True,
                check=False,
            )

            self.assertNotEqual(result.returncode, 0)
            self.assertIn("UnpicklingError", result.stderr)
            self.assertFalse(output_dir.exists())


if __name__ == "__main__":
    unittest.main()
