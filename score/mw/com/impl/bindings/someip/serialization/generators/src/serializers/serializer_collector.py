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

"""Select concrete service deployments for serializer generation."""

from score.ecu_model.communication.binding import NetworkKind
from score.ecu_model.communication.service_interface import ServiceInterface
from score.ecu_model.model import ModelRegistry


class SerializerCollector:
    """Select serializer inputs from the model's service-interface section."""

    @staticmethod
    def collect() -> tuple[ServiceInterface, ...]:
        """Collect registered SOME/IP service-interface deployments."""
        return tuple(ModelRegistry.get_all_service_interfaces(network=NetworkKind.SOMEIP).values())
