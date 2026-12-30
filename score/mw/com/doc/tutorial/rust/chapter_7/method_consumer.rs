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

// Consumer side of the method API, for the generated VehicleMethodsInterface.
//
// Methods are called as async functions with copied arguments, or with zero-copy arguments that are allocated,
// written and then passed to the call. The LoLa runtime does not support zero-copy arguments yet: `allocate()`
// returns an error there.
use std::time::{Duration, Instant};

use score_com::{
    Builder, FindServiceSpecifier, InstanceSpecifier, Interface, MethodCaller, MethodInArgMaybeUninit, Runtime,
    ServiceDiscovery,
};

use com_api_gen::{Tire, VehicleMethodsInterface};

pub type VehicleMethodConsumer<R> = <VehicleMethodsInterface as Interface>::Consumer<R>;

/// Finds the service and builds a consumer, or returns `None` when that does not succeed within `timeout`.
// [rust-method-consumer-discovery-start]
pub fn create_consumer_method<R: Runtime>(
    runtime: &R,
    service_id: InstanceSpecifier,
    timeout: Duration,
) -> Option<VehicleMethodConsumer<R>> {
    let deadline = Instant::now() + timeout;
    loop {
        let available_service_instances = runtime
            .find_service::<VehicleMethodsInterface>(FindServiceSpecifier::Specific(service_id.clone()))
            .get_available_instances()
            .expect("Failed to get available service instances");
        if let Some(consumer_builder) = available_service_instances.into_iter().next() {
            // The service can be found before its methods are ready. Building the consumer fails then: try again.
            match consumer_builder.build() {
                Ok(consumer) => return Some(consumer),
                Err(e) => eprintln!("Failed to build consumer instance, retrying: {:?}", e),
            }
        }
        if Instant::now() > deadline {
            return None;
        }
        std::thread::sleep(Duration::from_millis(100));
    }
}
// [rust-method-consumer-discovery-end]

// Method calls return `impl Future<Output = score_com::Result<T>>`, so they must be `.await`ed.

// A method without a return value, called with copied arguments and with zero-copy arguments.
// [rust-method-consumer-call-start]
pub async fn consumer_processing<R: Runtime>(consumer: &VehicleMethodConsumer<R>) {
    // Copy path: two arguments method.
    let tire1 = Tire { pressure: 31.0 };
    let tire2 = Tire { pressure: 32.0 };
    match consumer.update_front_tires_pressure(tire1, tire2).await {
        Ok(_) => println!("Successfully called update_front_tires_pressure method"),
        Err(e) => eprintln!("Failed to call update_front_tires_pressure method: {:?}", e),
    }

    // Zero-copy path: allocate, write both args, then call the same method with allocated args.
    match consumer.update_front_tires_pressure.allocate() {
        Ok((uninit1, uninit2)) => {
            let tire1ptr = uninit1.write(Tire { pressure: 36.0 });
            let tire2ptr = uninit2.write(Tire { pressure: 37.0 });
            match consumer.update_front_tires_pressure(tire1ptr, tire2ptr).await {
                Ok(_) => println!("Successfully called update_front_tires_pressure method with allocated args"),
                Err(e) => eprintln!(
                    "Failed to call update_front_tires_pressure method with allocated args: {:?}",
                    e
                ),
            }
        },
        Err(e) => println!("Zero-copy arguments are not available: {:?}", e),
    }
}
// [rust-method-consumer-call-end]

// A method that is not just a thin wrapper around a field's get/set: it takes two Tire
// readings and returns a distinct computed result type (PressureImbalance), demonstrating both
// the copy path and the zero-copy path.
pub async fn consumer_calculate_pressure_imbalance<R: Runtime>(consumer: &VehicleMethodConsumer<R>) {
    // Copy path: two arguments, copied into the method call.
    let tire1 = Tire { pressure: 30.0 };
    let tire2 = Tire { pressure: 32.0 };
    match consumer.calculate_pressure_imbalance(tire1, tire2).await {
        Ok(imbalance) => println!("Calculated pressure imbalance: {:?}", *imbalance),
        Err(e) => eprintln!("Failed to call calculate_pressure_imbalance method: {:?}", e),
    }

    // Zero-copy path: allocate, write both args, then call the same method with allocated args.
    match consumer.calculate_pressure_imbalance.allocate() {
        Ok((uninit1, uninit2)) => {
            let tire1ptr = uninit1.write(Tire { pressure: 33.0 });
            let tire2ptr = uninit2.write(Tire { pressure: 34.0 });
            match consumer.calculate_pressure_imbalance(tire1ptr, tire2ptr).await {
                Ok(imbalance) => println!("Calculated pressure imbalance with allocated args: {:?}", *imbalance),
                Err(e) => eprintln!(
                    "Failed to call calculate_pressure_imbalance method with allocated args: {:?}",
                    e
                ),
            }
        },
        Err(e) => println!("Zero-copy arguments are not available: {:?}", e),
    }
}
