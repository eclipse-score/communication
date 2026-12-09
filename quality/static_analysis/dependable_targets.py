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
"""Discover configured implementation targets from the architecture model."""

import json
import subprocess
import warnings


ROOT_KIND = "_dependable_element_index"
COMPONENT_KIND = "_component_test"
UNIT_KIND = "_unit"


def collect_implementations(results, roots):
    rules = {result["target"]["rule"]["name"]: result["target"]["rule"] for result in results}
    pending = list(roots)
    if not pending:
        raise ValueError("No dependable elements found")
    visited = set()
    implementations = set()
    empty_units = []
    while pending:
        label = pending.pop()
        if label in visited:
            continue
        visited.add(label)
        if label not in rules:
            raise ValueError(f"Missing architecture target: {label}")
        rule = rules[label]
        attributes = {attribute["name"]: attribute for attribute in rule["attribute"]}
        if rule["ruleClass"] in (ROOT_KIND, COMPONENT_KIND):
            pending.extend(attributes["components"].get("stringListValue", []))
        elif rule["ruleClass"] == UNIT_KIND:
            targets = attributes["implementation"].get("stringListValue", [])
            if not targets:
                empty_units.append(label)
            implementations.update(targets)
        else:
            raise ValueError(f"Unexpected architecture rule for {label}: {rule['ruleClass']}")
    if not implementations:
        raise ValueError("No dependable-element implementations found")
    if empty_units:
        warnings.warn(f"Units without configured implementations: {', '.join(sorted(empty_units))}")
    return sorted(implementations)


def _bazel(source_root, *args):
    return subprocess.check_output(["bazel", *args], cwd=source_root, text=True)


def discover_implementations(source_root, build_configs):
    roots = _bazel(source_root, "query", f'kind("{ROOT_KIND} rule", //...)', "--output=label").split()
    if not roots:
        raise ValueError("No dependable elements found")
    kinds = "|".join((ROOT_KIND, COMPONENT_KIND, UNIT_KIND))
    candidates = _bazel(
        source_root,
        "query",
        f'kind("({kinds}) rule", deps(set({" ".join(roots)})))',
        "--output=label",
    ).split()
    configs = ["--config=codeql", *(f"--config={config}" for config in build_configs)]
    expression = f"config(set({' '.join(candidates)}), target)"
    graph = json.loads(_bazel(source_root, "cquery", expression, *configs, "--output=jsonproto"))
    implementations = collect_implementations(graph["results"], roots)

    expression = f"config(set({' '.join(implementations)}), target)"
    status = _bazel(
        source_root,
        "cquery",
        expression,
        *configs,
        "--output=starlark",
        '--starlark:expr=str(target.label) + " " + str("IncompatiblePlatformProvider" in providers(target))',
    )
    compatible = []
    checked = set()
    for line in status.splitlines():
        label, incompatible = line.rsplit(" ", 1)
        label = label.removeprefix("@@") if label.startswith("@@//") else label
        if label in checked:
            raise ValueError(f"Duplicate compatibility result for {label}")
        checked.add(label)
        if incompatible == "False":
            compatible.append(label)
        elif incompatible == "True":
            print(f"Skipping platform-incompatible implementation: {label}", flush=True)
        else:
            raise ValueError(f"Unexpected cquery compatibility result: {line}")
    if checked != set(implementations):
        raise ValueError(f"Incomplete compatibility results: expected {implementations}, got {sorted(checked)}")
    if not compatible:
        raise ValueError("No compatible dependable-element implementations found")
    return sorted(set(compatible))
