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

//! Consumer application of the VehicleMethods service: calls each method of the producer.
//! The futures are driven with `futures::executor::block_on()`, any other executor works as well.

mod method_consumer;

use clap::Parser;
use futures::executor::block_on;
use score_com::InstanceSpecifier;
use std::path::PathBuf;
use std::time::Duration;

use score_log as log;

/// Instance specifier of the VehicleMethods service, as configured in `etc/consumer_config.json`.
const METHODS_INSTANCE_SPECIFIER: &str = "/Vehicle/Methods/Instance";
const DEFAULT_CONSUMER_CONFIG_PATH: &str = "./score/mw/com/doc/tutorial/rust/chapter_7/etc/consumer_config.json";

#[derive(Parser)]
struct Arguments {
    #[arg(short, long, default_value = DEFAULT_CONSUMER_CONFIG_PATH)]
    service_instance_manifest: PathBuf,
}

fn main() {
    tutorial_common::init_logging();
    let args = Arguments::parse();
    let runtime = tutorial_common::create_lola_runtime(&args.service_instance_manifest);

    let service_id = InstanceSpecifier::new(METHODS_INSTANCE_SPECIFIER).expect("Failed to create InstanceSpecifier");
    let consumer = method_consumer::create_consumer_method(&runtime, service_id, Duration::from_secs(10))
        .expect("VehicleMethods service not found, start the producer first");

    block_on(method_consumer::consumer_processing(&consumer));
    block_on(method_consumer::consumer_calculate_pressure_imbalance(&consumer));
    log::info!("Consumer operation completed");
}
