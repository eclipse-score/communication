# *******************************************************************************
# Copyright (c) 2025 Contributors to the Eclipse Foundation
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
"""Test that verifies the set of public targets hasn't changed unexpectedly."""

import os
import sys
import difflib

from quality.visibility_guard.parser import (
    get_all_public_targets,
    get_sbom_product_targets,
    render_sbom_product_targets_bzl,
)


def find_repo_root():
    """Find the repository root directory."""
    # BUILD_WORKSPACE_DIRECTORY is set by `bazel run`
    workspace_dir = os.environ.get("BUILD_WORKSPACE_DIRECTORY", "")
    if workspace_dir and os.path.exists(os.path.join(workspace_dir, "MODULE.bazel")):
        return workspace_dir

    # In `bazel test`, resolve the real path of this script (symlinked from source)
    real_script = os.path.realpath(__file__)
    path = os.path.dirname(real_script)
    while path != "/" and not os.path.exists(os.path.join(path, "MODULE.bazel")):
        path = os.path.dirname(path)
    if os.path.exists(os.path.join(path, "MODULE.bazel")):
        return path

    return None


def check_content(expected, actual, ok_message, fail_message, expected_name, actual_name):
    if actual == expected:
        print(ok_message)
        return True

    diff = difflib.unified_diff(
        expected.splitlines(keepends=True),
        actual.splitlines(keepends=True),
        fromfile=expected_name,
        tofile=actual_name,
    )
    print(f"{fail_message}\n")
    print("".join(diff))
    print(
        "\nIf this change is intentional, regenerate the files with:"
        "\n  bazel run //quality/visibility_guard:generate_golden"
    )
    return False


def main():
    repo_root = find_repo_root()
    if not repo_root:
        print("ERROR: Could not find repository root (MODULE.bazel)")
        sys.exit(1)

    golden_path = os.path.join(repo_root, "quality", "visibility_guard", "public_targets.golden")

    if not os.path.exists(golden_path):
        print("ERROR: Golden file not found at:", golden_path)
        print("Generate it with: bazel run //quality/visibility_guard:generate_golden")
        sys.exit(1)

    # Get current public targets
    actual_targets = get_all_public_targets(repo_root)
    actual_content = "\n".join(actual_targets) + "\n"

    # Read golden file
    with open(golden_path, "r") as f:
        golden_content = f.read()

    golden_ok = check_content(
        golden_content,
        actual_content,
        f"OK: {len(actual_targets)} public targets match golden file.",
        "FAIL: Public targets have changed!",
        "public_targets.golden (expected)",
        "actual public targets",
    )

    sbom_path = os.path.join(repo_root, "quality", "sbom", "product_targets.bzl")
    sbom_content = ""
    if os.path.exists(sbom_path):
        with open(sbom_path, "r") as f:
            sbom_content = f.read()
    sbom_ok = check_content(
        sbom_content,
        render_sbom_product_targets_bzl(*get_sbom_product_targets(repo_root)),
        "OK: SBOM product targets match product_targets.bzl.",
        "FAIL: SBOM product targets have changed!",
        "product_targets.bzl (expected)",
        "actual SBOM product targets",
    )

    sys.exit(0 if golden_ok and sbom_ok else 1)


if __name__ == "__main__":
    main()
