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

Chapter 7: Methods
==================

Methods use the `Method(...)` syntax, symmetric to `Event<T>` and `Field<T, ...>`:

.. literalinclude:: ../common/com-api-gen/com_api_gen.rs
   :language: rust
   :start-after: [rust-methods-interface-start]
   :end-before: [rust-methods-interface-end]
   :caption: common/com-api-gen/com_api_gen.rs

As for events, the C++ side of the interface is generated as well. Each method is exported with
`EXPORT_MW_COM_METHOD`, see `common/com-api-gen/vehicle_gen.h` and `common/com-api-gen/vehicle_gen.cpp`.

Producer side
~~~~~~~~~~~~~

The producer registers one handler per method on the producer returned by `init()`. A handler returns a
future, so the application chooses the executor. Forgetting a handler is a compile error, because `offer()`
only becomes available after all handlers are registered.

.. literalinclude:: method_producer.rs
   :language: rust
   :start-after: [rust-method-producer-start]
   :end-before: [rust-method-producer-end]
   :caption: method_producer.rs

Handlers can be called concurrently by the runtime, so shared data needs synchronization.

Consumer side
~~~~~~~~~~~~~

The service can be found before its methods are ready. Building the consumer fails in that case, so the
sample retries until a deadline:

.. literalinclude:: method_consumer.rs
   :language: rust
   :start-after: [rust-method-consumer-discovery-start]
   :end-before: [rust-method-consumer-discovery-end]
   :caption: method_consumer.rs

The consumer calls methods as async functions. Arguments are either copied into the call, or allocated with
`allocate()`, written, and passed without a copy:

.. literalinclude:: method_consumer.rs
   :language: rust
   :start-after: [rust-method-consumer-call-start]
   :end-before: [rust-method-consumer-call-end]
   :caption: method_consumer.rs

.. note::

   On the LoLa runtime a call is synchronous: the future blocks the thread that polls it until the producer's
   handler has returned. Zero-copy arguments are not supported by the LoLa runtime yet, `allocate()` returns
   `ZeroCopyNotSupported`.

Configuration
~~~~~~~~~~~~~

Methods are configured like events: a `methodId` per method in the service type, and a `queueSize` per method
in the service instance, which limits the number of calls a consumer can have in flight. A call beyond it
returns an error.

.. literalinclude:: etc/producer_config.json
   :language: json
   :caption: etc/producer_config.json

The producer and the consumer use their own configuration file, `etc/producer_config.json` and
`etc/consumer_config.json`. They only differ in `applicationID`: `score::mw::com` identifies a process by its
`applicationID`, so every process needs its own.

Running
~~~~~~~

Start the producer first, then the consumer, each in its own terminal:

.. code-block:: bash

   bazel run //score/mw/com/doc/tutorial/rust/chapter_7:method_producer_app
   bazel run //score/mw/com/doc/tutorial/rust/chapter_7:method_consumer_app

A single interface can combine events, fields and methods. A compile-only example is in
`common/mixed_monitor.rs`.

For the design background see the
`method design document <https://github.com/eclipse-score/communication/blob/main/score/mw/com/rust/design/design_document_method.md>`__.
