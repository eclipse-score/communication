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

"""Load a trusted ECU-model pickle and dispatch the selected generator entry point."""

import argparse
from pathlib import Path

from score.ecu_model.model import ModelRegistry
from score.generators.cpp_datatypes.datatypes.datatype_generator import DatatypeGenerator
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator import (
    SerializerGenerator,
)


class GeneratorRunner:
    """Load the model once and invoke one generator entry point."""

    def run(
        self,
        input_path: Path,
        output_dir: Path,
        validate_model: bool = False,
        *,
        submodule: str = "interface_serializers",
    ) -> None:
        """Load the model once and stop on the first loading or generation error."""
        generator_type = {
            "interface_serializers": SerializerGenerator,
            "datatypes": DatatypeGenerator,
        }[submodule]
        ModelRegistry.deserialize(input_path.read_bytes(), validate_model=validate_model)

        output_dir.mkdir(parents=True, exist_ok=True)
        try:
            generator_type().generate(output_dir)
        except Exception as error:
            raise RuntimeError(f"{generator_type.__name__} generation failed") from error


def main() -> None:
    """Parse Bazel-supplied paths and invoke the generator runner."""
    argument_parser = argparse.ArgumentParser(description=__doc__)
    argument_parser.add_argument("--input", type=Path, required=True)
    argument_parser.add_argument("--output-dir", type=Path, required=True)
    argument_parser.add_argument("--validate-model", action="store_true")
    argument_parser.add_argument(
        "--submodule",
        choices=("interface_serializers", "datatypes"),
        default="interface_serializers",
        help="Select interface serializers or datatype headers.",
    )
    arguments = argument_parser.parse_args()
    GeneratorRunner().run(
        arguments.input,
        arguments.output_dir,
        validate_model=arguments.validate_model,
        submodule=arguments.submodule,
    )


if __name__ == "__main__":
    main()
