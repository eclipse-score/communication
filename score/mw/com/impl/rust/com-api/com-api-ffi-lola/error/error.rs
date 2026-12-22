/*******************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * <https://www.apache.org/licenses/LICENSE-2.0>
 *
 * SPDX-License-Identifier: Apache-2.0
 *******************************************************************************/

/// Both `Debug` and `ScoreDebug` are derived because `score_log` macros require `ScoreDebug`,
/// while `Debug` is needed for standard Rust formatting.
use score_log::ScoreDebug;
use thiserror::Error;

/// Errors reported by `FFIBridge` operations.
#[derive(Debug, ScoreDebug, Error, Clone, Copy, PartialEq, Eq)]
pub enum Error {
    /// `FFIBridge::find_service` could not find a service container.
    #[error("Service not found, which may not be available currently or accessible")]
    ServiceNotFound,
}
