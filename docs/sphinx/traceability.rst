..
   Copyright (c) 2026 Contributors to the Eclipse Foundation
   SPDX-License-Identifier: Apache-2.0

Requirement-to-test traceability
================================

Requirements are generated from TRLC. Test results are supplied separately for
the current build; if none are supplied, no test traceability is claimed.
A trace records an annotation, not a claim of full or partial verification.

.. needimport:: traceability_requirements.json
   :version: 1.0

.. needimport:: traceability_tests.json
   :version: 0.0.0

Requirements traced by tests
----------------------------

.. needtable::
   :filter: type == "comp_req" and traces_back
   :columns: ID;TITLE;traces_back

Test outcomes
-------------

.. needtable::
   :filter: type == "testcase"
   :columns: ID;TITLE;test_result;requirement_coverage;traces

Trace relationships
-------------------

.. needflow::
   :filter: (type == "comp_req" and traces_back) or (type == "testcase" and traces)
   :link_types: traces
