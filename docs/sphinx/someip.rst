..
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

:orphan:

SOME/IP
=======

Overview
--------

The SOME/IP dependable element connects mw::com to SOME/IP networks.
It consists of:

* **Transport Module**: sends and receives SOME/IP datagrams over UDP and maps them onto
  LoLa services (Linux process or QNX io-sock module).
* **Routing Control Protocol**: message protocol between the SD daemon and the
  routing module.
* **SD Daemon**: SOME/IP service discovery.

The component is in ``development`` maturity, integrity level QM.

See :doc:`score/someip/doc/index` for the full overview and
:doc:`docs/sphinx/someip_index/index` for the dependable element documentation.
