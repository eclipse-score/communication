/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/

// Producer side of the method API, for the generated VehicleMethodsInterface.
//
// The handlers are registered after `init()` and before `offer()`. `offer()` only becomes available once every
// method has a handler, so a missing handler is a compile error. A direct call to `offer()` without `init()`
// panics.
// The runtime can call the handlers concurrently, so shared data needs synchronization.
use score_com::{Builder, InstanceSpecifier, Interface, Producer, Runtime};

use com_api_gen::{PressureImbalance, Tire, VehicleMethodsInterface};

pub type VehicleMethodOfferedProducer<R> =
    <<VehicleMethodsInterface as Interface>::Producer<R> as Producer<R>>::OfferedProducer;

// [rust-method-producer-start]
pub fn create_producer_method<R: Runtime>(
    runtime: &R,
    service_id: InstanceSpecifier,
) -> VehicleMethodOfferedProducer<R> {
    let producer_builder = runtime.producer_builder::<VehicleMethodsInterface>(service_id);
    let producer = producer_builder.build().expect("Failed to build producer instance");
    producer
        .init()
        // register method handler like function pointer.
        // The handler returns a future of the result, the application chooses the executor.
        .register_update_front_tires_pressure_handler(|tire1: &Tire, tire2: &Tire| {
            println!(
                "Received update_front_tires_pressure call with tire1: {:?}, tire2: {:?}",
                tire1, tire2
            );
            async {}
        })
        .register_calculate_pressure_imbalance_handler(process_pressure_imbalance)
        .offer()
        .expect("Failed to offer producer instance")
}
// [rust-method-producer-end]

fn process_pressure_imbalance(tire1: &Tire, tire2: &Tire) -> std::future::Ready<PressureImbalance> {
    // Unlike a plain update/get pair, this handler is not a thin wrapper around a field's
    // get/set: it computes a derived result (PressureImbalance) from two Tire readings.
    // The returned future must not borrow from the arguments, so the result is computed first.
    println!(
        "Received calculate_pressure_imbalance call with tire1: {:?}, tire2: {:?}",
        tire1, tire2
    );
    std::future::ready(PressureImbalance {
        delta_kpa: (tire1.pressure - tire2.pressure).abs(),
    })
}
