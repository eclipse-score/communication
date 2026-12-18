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

//! Producer application of the VehicleMethods service: offers the service and serves method calls.

mod method_producer;

use clap::Parser;
use score_com::InstanceSpecifier;
use std::path::PathBuf;
use std::time::Duration;

use score_log as log;

/// Instance specifier of the VehicleMethods service, as configured in `etc/producer_config.json`.
const METHODS_INSTANCE_SPECIFIER: &str = "/Vehicle/Methods/Instance";
const DEFAULT_PRODUCER_CONFIG_PATH: &str = "./score/mw/com/doc/tutorial/rust/chapter_7/etc/producer_config.json";

#[derive(Parser)]
struct Arguments {
    #[arg(short, long, default_value = DEFAULT_PRODUCER_CONFIG_PATH)]
    service_instance_manifest: PathBuf,

    /// How long the service is offered, in seconds.
    #[arg(short = 't', long, default_value_t = 30)]
    serve_seconds: u64,
}

fn main() {
    tutorial_common::init_logging();
    let args = Arguments::parse();
    let runtime = tutorial_common::create_lola_runtime(&args.service_instance_manifest);

    let service_id = InstanceSpecifier::new(METHODS_INSTANCE_SPECIFIER).expect("Failed to create InstanceSpecifier");
    let _offered_producer = method_producer::create_producer_method(&runtime, service_id);
    log::info!("VehicleMethods service offered");

    // The handlers are called by the runtime, the main thread only keeps the service offered.
    std::thread::sleep(Duration::from_secs(args.serve_seconds));
    log::info!("Producer operation completed");
}
