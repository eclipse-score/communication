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
from score.ecu_model.model import ModelRegistry, RegisteredModelElement
from score.generators.src import generator_runner


class GeneratorRunnerTest(unittest.TestCase):
    """Exercise dispatch through the runner's public interface."""

    def setUp(self):
        """Isolate the model objects created by the test fixtures."""
        ModelRegistry.elements.clear()
        self.addCleanup(ModelRegistry.elements.clear)

    def test_default_and_interfaces_emit_only_required_headers_and_visitors(self):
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
            results = []
            for submodule in ("default", "interfaces"):
                output = root / submodule
                generator_runner.GeneratorRunner().run(model, output, submodule=submodule)
                for header in (output / "datatype_headers").rglob("*.h"):
                    content = header.read_text(encoding="utf-8")
                    self.assertNotIn("SCORE_STRUCT_VISITABLE", content)
                    self.assertNotIn("visitor/", content)
                visitor = (output / "datatype_visitors/Record.h").read_text(encoding="utf-8")
                self.assertIn('#include "datatype_headers/Record.h"', visitor)
                self.assertIn('#include "datatype_visitors/Child.h"', visitor)
                self.assertIn("SCORE_STRUCT_VISITABLE(Record, child)", visitor)
                self.assertFalse((output / "datatype_headers/Unused.h").exists())
                results.append(
                    {
                        path.relative_to(output).as_posix(): path.read_text(encoding="utf-8")
                        for path in output.rglob("*")
                        if path.is_file()
                    }
                )
            self.assertEqual(results[0], results[1])

    def test_mode_invokes_one_entry_point_and_loads_model_once(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            element = RegisteredModelElement(description="shared model element")
            model = {"data_types": {element.id: element}, "service_interfaces": {}}
            payload = pickle.dumps(model)
            input_path.write_bytes(payload)
            output_dir = Path(temporary_directory) / "nested" / "out"
            for submodule in ("default", "interfaces", "datatypes"):
                with (
                    self.subTest(submodule=submodule),
                    patch.object(generator_runner, "DatatypeGenerator") as datatype,
                    patch.object(generator_runner, "SerializerGenerator") as serializer,
                    patch.object(ModelRegistry, "deserialize", wraps=ModelRegistry.deserialize) as deserialize,
                ):
                    generator_runner.GeneratorRunner().run(input_path, output_dir, submodule=submodule)
                    selected, other = (datatype, serializer) if submodule == "datatypes" else (serializer, datatype)
                    selected.assert_called_once_with()
                    selected.return_value.generate.assert_called_once_with(output_dir)
                    other.assert_not_called()
                    deserialize.assert_called_once_with(payload, validate_model=False)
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

    def test_generation_failure_identifies_generator_and_stops_subsequent_calls(self):
        """A failed selected generator preserves its cause without invoking another entry."""
        failure = ValueError("invalid datatype")

        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(pickle.dumps({"data_types": {}, "service_interfaces": {}}))
            output_dir = Path(temporary_directory) / "out"
            with (
                patch.object(generator_runner.DatatypeGenerator, "generate", side_effect=failure),
                patch.object(generator_runner, "SerializerGenerator") as serializer,
                self.assertRaisesRegex(RuntimeError, "DatatypeGenerator generation failed") as raised,
            ):
                generator_runner.GeneratorRunner().run(input_path, output_dir, submodule="datatypes")

        self.assertIs(raised.exception.__cause__, failure)
        serializer.assert_not_called()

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

    def test_serializer_failure_preserves_its_cause_and_generator_context(self):
        """Serializer failures remain distinguishable from datatype generation failures."""
        failure = ValueError("invalid serializer layout")
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            input_path.write_bytes(pickle.dumps({"data_types": {}, "service_interfaces": {}}))
            output_dir = Path(temporary_directory) / "out"
            with (
                patch.object(generator_runner.SerializerGenerator, "generate", side_effect=failure),
                self.assertRaisesRegex(RuntimeError, "SerializerGenerator generation failed") as raised,
            ):
                generator_runner.GeneratorRunner().run(input_path, output_dir)

        self.assertIs(raised.exception.__cause__, failure)

    def test_main_passes_parsed_paths_to_runner(self):
        """The CLI forwards paths, registry validation and the selected entry point."""
        for submodule in (None, "default", "interfaces", "datatypes"):
            with self.subTest(submodule=submodule):
                arguments = ["generator_runner", "--input", "model.pkl", "--output-dir", "generated"]
                if submodule is not None:
                    arguments.extend(("--submodule", submodule))
                with patch.object(sys, "argv", arguments), patch.object(generator_runner.GeneratorRunner, "run") as run:
                    generator_runner.main()

                run.assert_called_once_with(
                    Path("model.pkl"),
                    Path("generated"),
                    validate_model=False,
                    submodule=submodule or "default",
                )

    def test_runner_can_enable_registry_validation(self):
        """The runner forwards validation to registry deserialization when requested."""
        with tempfile.TemporaryDirectory() as temporary_directory:
            input_path = Path(temporary_directory) / "model.pkl"
            payload = pickle.dumps({"data_types": {}, "service_interfaces": {}})
            input_path.write_bytes(payload)
            with (
                patch.object(generator_runner, "DatatypeGenerator"),
                patch.object(ModelRegistry, "deserialize", wraps=ModelRegistry.deserialize) as deserialize,
            ):
                generator_runner.GeneratorRunner().run(
                    input_path, Path(temporary_directory) / "out", True, submodule="datatypes"
                )
        deserialize.assert_called_once_with(payload, validate_model=True)

    def test_cli_forwards_registry_validation_and_entry_selection(self):
        arguments = [
            "generator_runner",
            "--input",
            "model.pkl",
            "--output-dir",
            "generated",
            "--validate-model",
            "--submodule",
            "datatypes",
        ]
        with patch.object(sys, "argv", arguments), patch.object(generator_runner.GeneratorRunner, "run") as run:
            generator_runner.main()
        run.assert_called_once_with(Path("model.pkl"), Path("generated"), validate_model=True, submodule="datatypes")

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

    def test_cli_returns_nonzero_when_pickle_loading_fails(self):
        """An uncaught loading error fails the generator process."""
        executable = (
            Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"] / "score/generators/generator_runner"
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
