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

"""Render SOME/IP member serializer IDs as a JSON report."""

import json
from collections.abc import Iterable, Mapping, Sequence
from typing import cast
from uuid import UUID

from score.ecu_model.communication.service_interface import Attribute, Broadcast, Method, ServiceInterface
from score.generators.cpp_datatypes.common.common_utils import stable_identifier_hash
from score.mw.com.impl.bindings.someip.serialization.generators.src.layout.element_layout import ElementLayout

type _Member = Attribute | Method | Broadcast


class LayoutJsonRenderer:
    """Render layouts grouped by interface and member kind."""

    def render(
        self,
        service_layouts: Sequence[tuple[ServiceInterface, Mapping[UUID, ElementLayout]]],
        datatype_ids: Mapping[UUID, str | Mapping[str, str]],
    ) -> str:
        """Return a deterministic JSON report of member datatype and layout IDs."""
        service_interfaces: dict[str, dict[str, dict[str, object]]] = {}
        for service, layouts in service_layouts:
            design = service.design_element
            service_name = ".".join(name.as_str for name in (*service.namespace.names, service.name))
            interface = service_interfaces.setdefault(
                service_name,
                {"fields": {}, "methods": {}, "events": {}},
            )
            self._add_members(
                interface["fields"], design.fully_qualified_name, design.attributes.values(), layouts, datatype_ids
            )
            self._add_members(
                interface["methods"], design.fully_qualified_name, design.methods.values(), layouts, datatype_ids
            )
            self._add_members(
                interface["events"], design.fully_qualified_name, design.broadcasts.values(), layouts, datatype_ids
            )

        report = {"service_interfaces": service_interfaces}
        return json.dumps(report, indent=2, sort_keys=True) + "\n"

    @staticmethod
    def _add_members(
        target: dict[str, object],
        interface_fqn: str,
        members: Iterable[_Member],
        layouts: Mapping[UUID, ElementLayout],
        datatype_ids: Mapping[UUID, str | Mapping[str, str]],
    ) -> None:
        for member in members:
            member_name = member.name.as_str
            member_fqn = f"{interface_fqn}.{member_name}"
            member_layouts = target.setdefault(member_name, {})
            layout_id = stable_identifier_hash(layouts[member.id].layout_id)
            if isinstance(member, Method):
                directions = (
                    (("request", member.inputs),)
                    if member.fire_and_forget
                    else (
                        ("request", member.inputs),
                        ("response", member.outputs),
                    )
                )
                member_layouts[member_fqn] = {
                    direction: {
                        "datatype_id": stable_identifier_hash(
                            cast(Mapping[str, str], datatype_ids[member.id])[direction]
                        ),
                        "layout_id": layout_id,
                    }
                    if arguments
                    else None
                    for direction, arguments in directions
                }
            elif isinstance(member, Broadcast) and not member.outputs:
                member_layouts[member_fqn] = None
            else:
                member_layouts[member_fqn] = {
                    "datatype_id": stable_identifier_hash(cast(str, datatype_ids[member.id])),
                    "layout_id": layout_id,
                }
