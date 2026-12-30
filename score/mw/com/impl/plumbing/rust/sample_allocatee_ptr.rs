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

///This crate gives same memory layout as SampleAllocateePtr in C++ implementation
///It can be used for FFI bindings where SampleAllocateePtr is needed
///It does not provide any functionality beyond memory layout compatibility
use core::fmt::Debug;
use std::mem::ManuallyDrop;

use common_rs::{BlankBinding, ConsumerEventDataControlLocalView, CustomDeleter, CxxOptional, SlotIndexType};

#[repr(C)]
struct SampleAllocateeTracker {
    _data: [u8; 0],
}

#[repr(C)]
struct SampleAllocateeGuard {
    _tracker: *mut SampleAllocateeTracker,
}

/// Opaque, correctly sized/aligned mirror of `lola::ProviderEventDataControlLocalView<>`, which is now stored
/// by value inside `lola::EventDataControlComposite` (instead of being referenced through a pointer).
#[repr(C, align(8))]
struct ProviderEventDataControlLocalViewStorage {
    _bytes: [u8; 24],
}

#[repr(C)]
struct EventDataControlComposite {
    _asil_qm_control_local_: ProviderEventDataControlLocalViewStorage,
    _asil_b_control_local_: CxxOptional<ProviderEventDataControlLocalViewStorage>,
    _ignore_qm_control_: bool,
}

#[repr(C)]
struct LolaSampleAllocateePtrBinding<T> {
    _managed_object: *mut T,
    _event_slot_index: SlotIndexType,
    _event_data_control_ptr: *mut EventDataControlComposite,
    _consumer_data_control_local_: *mut ConsumerEventDataControlLocalView,
}

#[repr(C)]
struct MockBinding<T> {
    _deleter: CustomDeleter,
    _ptr: *mut T,
}

/// Mirror of `someip::SampleAllocateePtr`. Unlike the LoLa counterpart it is not templated on the sample type on
/// the C++ side, but the generic parameter is kept here so that all alternatives of the variant share one shape.
#[cfg(feature = "someip_binding")]
#[repr(C)]
struct SomeIpSampleAllocateePtrBinding<T> {
    _managed_object: *mut T,
    _event_slot_index: SlotIndexType,
    _slot_allocation_control: *mut core::ffi::c_void,
}

#[cfg(feature = "someip_binding")]
#[repr(C)]
union SomeIpSampleAllocateePtrVariant<T> {
    _variant: ManuallyDrop<SomeIpSampleAllocateePtrBinding<T>>,
}

#[repr(C)]
union MockBindingVariant<T> {
    _variant: ManuallyDrop<MockBinding<T>>,
    #[cfg(feature = "someip_binding")]
    _someip: ManuallyDrop<SomeIpSampleAllocateePtrVariant<T>>,
}

#[repr(C)]
union LolaSampleAllocateePtrVariant<T> {
    _variant: ManuallyDrop<LolaSampleAllocateePtrBinding<T>>,
    _mock_binding: ManuallyDrop<MockBindingVariant<T>>,
}

#[repr(C)]
union BlankVariant<T> {
    _variant: ManuallyDrop<BlankBinding>,
    _other: ManuallyDrop<LolaSampleAllocateePtrVariant<T>>,
}

// Must match the alternative order of
// std::variant<score::cpp::blank, lola::SampleAllocateePtr, mock_binding::SampleAllocateePtr
//              [, someip::SampleAllocateePtr]>
// in score/mw/com/impl/plumbing/sample_allocatee_ptr.h.
const VARIANT_INDEX_BLANK: u8 = 0;
const VARIANT_INDEX_LOLA: u8 = 1;
const VARIANT_INDEX_MOCK: u8 = 2;
#[cfg(feature = "someip_binding")]
const VARIANT_INDEX_SOMEIP: u8 = 3;

#[repr(C)]
struct AllocationVariant<T> {
    _data: BlankVariant<T>,
    _index: u8,
}

#[repr(C, align(16))]
pub struct SampleAllocateePtr<T> {
    _internal: AllocationVariant<T>,
    _allocatee_guard: CxxOptional<SampleAllocateeGuard>,
}

// SAFETY: There is no connection of any data to a particular thread, also not on C++ side.
// Therefore, it is safe to send this struct to another thread.
unsafe impl<T> Send for SampleAllocateePtr<T> {}

impl<T> Debug for SampleAllocateePtr<T> {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        let state = match self._internal._index {
            VARIANT_INDEX_BLANK => "Blank",
            VARIANT_INDEX_LOLA => "LolaSampleAllocateePtr",
            VARIANT_INDEX_MOCK => "UniquePtr",
            #[cfg(feature = "someip_binding")]
            VARIANT_INDEX_SOMEIP => "SomeIpSampleAllocateePtr",
            _ => "Unknown",
        };

        f.debug_struct("SampleAllocateePtr").field("state", &state).finish()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use test_helper_size_ffi_rs::SampleAllocateePtrLola;
    use test_utils_rs::*;

    #[test]
    fn test_sample_allocatee_ptr_variant_int32_size() {
        let cpp_size = SampleAllocateePtrLola::get_variant_int32();
        verify_size_and_align!(SampleAllocateePtr<i32>, cpp_size, "SampleAllocateePtr<i32>");
    }

    #[test]
    fn test_sample_allocatee_ptr_variant_u8_size() {
        let cpp_size = SampleAllocateePtrLola::get_variant_unsigned_char();
        verify_size_and_align!(SampleAllocateePtr<u8>, cpp_size, "SampleAllocateePtr<u8>");
    }

    #[test]
    fn test_sample_allocatee_ptr_variant_u64_size() {
        let cpp_size = SampleAllocateePtrLola::get_variant_unsigned_long_long();
        verify_size_and_align!(SampleAllocateePtr<u64>, cpp_size, "SampleAllocateePtr<u64>");
    }

    #[test]
    fn test_sample_allocatee_ptr_variant_user_defined_type_size() {
        let cpp_size = SampleAllocateePtrLola::get_variant_user_defined_type();
        verify_size_and_align!(SampleAllocateePtr<UserType>, cpp_size, "SampleAllocateePtr<UserType>");
    }

    #[test]
    fn test_event_data_control_composite_size() {
        let cpp_size = SampleAllocateePtrLola::get_event_data_control_composite_size();
        verify_size_and_align!(EventDataControlComposite, cpp_size, "EventDataControlComposite");
    }

    #[test]
    fn test_sample_allocatee_ptr_size() {
        let cpp_size = SampleAllocateePtrLola::get_sample_allocatee_ptr_size();
        verify_size_and_align!(
            LolaSampleAllocateePtrBinding<i32>,
            cpp_size,
            "LolaSampleAllocateePtrBinding<i32>"
        );
    }

    #[test]
    #[cfg(feature = "someip_binding")]
    fn test_someip_sample_allocatee_ptr_size() {
        let cpp_size = SampleAllocateePtrLola::get_someip_sample_allocatee_ptr_size();
        verify_size_and_align!(
            SomeIpSampleAllocateePtrBinding<i32>,
            cpp_size,
            "SomeIpSampleAllocateePtrBinding<i32>"
        );
    }

    #[test]
    #[should_panic(expected = "size mismatch")]
    fn test_negative_allocatee_ptr_size_mismatch() {
        let cpp_size = SampleAllocateePtrLola::get_variant_int32();
        let incorrect = cpp_size.size + 1;
        assert_eq!(incorrect, cpp_size.size, "SampleAllocateePtr size mismatch!");
    }

    #[test]
    #[should_panic(expected = "align mismatch")]
    fn test_negative_allocatee_ptr_align_mismatch() {
        let cpp_size = SampleAllocateePtrLola::get_variant_int32();
        let incorrect = cpp_size.align + 1;
        assert_eq!(incorrect, cpp_size.align, "SampleAllocateePtr align mismatch!");
    }
}
