/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#ifndef SCORE_MW_COM_IMPL_PLUMBING_SAMPLE_PTR_H
#define SCORE_MW_COM_IMPL_PLUMBING_SAMPLE_PTR_H

#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
#include "score/mw/com/impl/e2e/e2e_result.h"
#endif
#include "score/mw/com/impl/sample_reference_tracker.h"

#include "score/mw/com/impl/bindings/lola/sample_ptr.h"
#include "score/mw/com/impl/bindings/mock_binding/sample_ptr.h"
#include "score/mw/com/impl/plumbing/sample_allocatee_ptr.h"

#include <score/blank.hpp>
#include <score/overload.hpp>

#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

namespace score::mw::com::impl
{

class ProxyEventBase;

/// \brief Binding agnostic reference to a sample received from a proxy event binding.
///
/// The class resembles std::unique_ptr but does not allocate. Instead, all pointer types from all supported bindings
/// need to be added to the variant so that this class can hold such an instance.
///
/// \tparam SampleType Data type referenced by this pointer.
template <typename SampleType>
class SamplePtr final
{
    // Suppress "AUTOSAR C++14 A11-3-1" rule finding.
    // The binding-independent proxy base is the sole owner of final E2E-result attachment.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend class ProxyEventBase;

  public:
    using pointer = const SampleType*;
    using element_type = const SampleType;

    /// Create an instance by taking ownership of one of the supported inner sample pointer types.
    ///
    /// \tparam BindingSamplePtrType The type of the sample pointer. Needs to be one of the types listed in the variant
    ///                              holding the actual pointer.
    /// \param binding_sample_ptr The binding-specific sample pointer.
    /// \param reference_guard Reference counting guard managing the count of SamplePtrs that are alive.
    /// \param raw_check_outcome Per-sample outcome of the binding's own E2E check. The binding cannot set the summary
    ///                          or historical health; ProxyEventBase completes the E2EResult before the sample reaches
    ///                          the application. Only available if E2E support is enabled
    ///                          (experimental_enable_e2e_protection).
    template <typename BindingSamplePtrType>
    SamplePtr(BindingSamplePtrType&& binding_sample_ptr,
              SampleReferenceGuard reference_guard
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
              ,
              const e2e::RawCheckOutcome raw_check_outcome = {}
#endif
              )
        : binding_sample_ptr_{std::forward<BindingSamplePtrType>(binding_sample_ptr)},
          reference_guard_{std::move(reference_guard)}
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
          ,
          e2e_result_{raw_check_outcome.data_integrity, raw_check_outcome.sequence}
#endif
    {
    }

    // Suppress "AUTOSAR C++14 A13-3-1", The rule states: "A function that contains “forwarding reference” as its
    // argument shall not be overloaded".
    // As we here have a different number of parameters, so no way of confusion on which function will be called.
    // coverity[autosar_cpp14_a13_3_1_violation]
    constexpr SamplePtr() noexcept : SamplePtr{score::cpp::blank{}, SampleReferenceGuard{}} {}

    // NOLINTBEGIN(google-explicit-constructor): Explanation provided below.
    // Clang tidy deviation: Constructor is not made explicit to allow implicit creation of a SamplePtr from a nullptr.
    // This simplifies code in many places e.g. allowing the default argument for a SamplePtr function argument to be a
    // nullptr: void TestFunc(SamplePtr<T> ptr = nullptr)
    // coverity[autosar_cpp14_a12_1_4_violation] see above rationale for clang-tidy
    // coverity[autosar_cpp14_a13_3_1_violation]
    constexpr SamplePtr(std::nullptr_t /* ptr */) noexcept : SamplePtr() {}
    // NOLINTEND(google-explicit-constructor): see above for detailed explanation

    SamplePtr(const SamplePtr<SampleType>&) = delete;
    // coverity[autosar_cpp14_a13_3_1_violation]
    SamplePtr(SamplePtr<SampleType>&& other) noexcept
        : binding_sample_ptr_{std::move(other.binding_sample_ptr_)},
          reference_guard_{std::move(other.reference_guard_)}
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
          ,
          e2e_result_{other.e2e_result_}
#endif
    {
        other.binding_sample_ptr_ = score::cpp::blank{};
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
        other.e2e_result_ = e2e::E2EResult{};
#endif
    }
    SamplePtr& operator=(const SamplePtr<SampleType>&) = delete;
    SamplePtr& operator=(SamplePtr<SampleType>&& other) & noexcept = default;

    /// \brief Rebind ctor converting a SamplePtr<OtherSampleType> into a SamplePtr<SampleType>.
    ///
    /// \details Since the binding layer is fully type-erased, all bindings' underlying sample pointer types
    /// (lola::SamplePtr, mock_binding::SamplePtr) are identical across all SamplePtr<X> instantiations. This allows a
    /// simple whole-variant Swap() to be used to implement the rebind, analogous to SampleAllocateePtr's rebind ctor.
    ///
    /// \tparam OtherSampleType source SampleType; only one of SampleType/OtherSampleType may be non-void, as the
    ///                         rebind is only meaningful between the type-erased (void) binding layer and the typed
    ///                         (non-void) binding independent layer.
    /// \param other SamplePtr to rebind from. Left in an invalid (blank) state afterwards.
    template <typename OtherSampleType>
    explicit SamplePtr(SamplePtr<OtherSampleType>&& other) noexcept : SamplePtr()
    {
        static_assert(std::is_void<SampleType>::value || std::is_void<OtherSampleType>::value,
                      "SamplePtr rebind is only supported between SamplePtr<void> (used on binding layer) and "
                      "SamplePtr<NonVoidType> (used on binding independent layer), not between two non-void types.");
        this->Swap(other);
    }

    SamplePtr& operator=(std::nullptr_t) noexcept
    {
        Reset();
        return *this;
    }

    ~SamplePtr() noexcept = default;

    // Suppress "AUTOSAR C++14 A15-5-3" rule finding. This rule states: "The std::terminate() function shall
    // not be called implicitly.". std::visit Throws std::bad_variant_access if
    // as-variant(vars_i).valueless_by_exception() is true for any variant vars_i in vars. The variant may only become
    // valueless if an exception is thrown during different stages. Since we don't throw exceptions, it's not possible
    // that the variant can return true from valueless_by_exception and therefore not possible that std::visit throws
    // an exception.
    // coverity[autosar_cpp14_a15_5_3_violation]
    pointer get() const noexcept
    {
        auto ptr_visitor = score::cpp::overload(
            // Suppress "AUTOSAR C++14 A7-1-7" rule finding. This rule states: "Each
            // expression statement and identifier declaration shall be placed on a
            // separate line.". Following line statement is fine, this happens due to
            // clang formatting.
            // coverity[autosar_cpp14_a7_1_7_violation]
            [](const lola::SamplePtr& lola_ptr) noexcept -> pointer {
                // Suppress "AUTOSAR C++14 M5-2-8" rule finding: "An object with integer type or pointer to void
                // type shall not be converted to an object with pointer type". The binding layer is fully
                // type-erased, so this cast from the type-erased binding pointer to the typed SamplePtr::pointer is
                // an inherent part of "un-erasing" the type on the binding independent layer.
                // coverity[autosar_cpp14_m5_2_8_violation]
                return static_cast<pointer>(lola_ptr.get());
            },
            // Suppress "AUTOSAR C++14 A8-4-12" rule finding. This rule states: "A std::unique_ptr shall be passed to a
            // function as: (1) a copy to express the function assumes ownership (2) an lvalue reference to express that
            // the function replaces the managed object"
            // This is a false positive, we here using lvalue reference.
            // coverity[autosar_cpp14_a8_4_12_violation : FALSE]
            // coverity[autosar_cpp14_a7_1_7_violation]
            [](const mock_binding::SamplePtr& mock_ptr) noexcept -> pointer {
                // coverity[autosar_cpp14_m5_2_8_violation]
                return static_cast<pointer>(mock_ptr.get());
            },
            // coverity[autosar_cpp14_a7_1_7_violation]
            [](const score::cpp::blank&) noexcept -> pointer {
                return nullptr;
            });
        return std::visit(ptr_visitor, binding_sample_ptr_);
    }

    // coverity[autosar_cpp14_a15_5_3_violation]
    pointer Get() const noexcept
    {
        return get();
    }

#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
    /// \brief Returns the E2E result associated with this received sample.
    /// \details Complete once the sample reaches the user: data_integrity and sequence come from the
    ///          ProxyEventBinding on construction, historical_health and summary from the binding independent
    ///          ProxyEvent via SetE2EResult. All kDisabled if no E2E check is configured.
    [[nodiscard]] e2e::E2EResult GetE2EResult() const
    {
        return e2e_result_;
    }
#endif

    /// \brief deref underlying managed object.
    ///
    /// Only enabled if the SampleType is not void
    /// \return ref of managed object.
    template <class T = SampleType, typename std::enable_if<!std::is_same<T, void>::value>::type* = nullptr>
    // coverity[autosar_cpp14_a15_5_3_violation]
    std::add_lvalue_reference_t<element_type> operator*() const noexcept
    {
        return *get();
    }

    // coverity[autosar_cpp14_a15_5_3_violation]
    pointer operator->() const noexcept
    {
        return get();
    }

    friend bool operator<(const SamplePtr& lhs_ptr, const SamplePtr& rhs_ptr) noexcept
    {
        return std::visit(score::cpp::overload(
                              [](const lola::SamplePtr& lhs, const lola::SamplePtr& rhs) noexcept -> bool {
                                  return lhs < rhs;
                              },
                              [](const auto&, const auto&) noexcept -> bool {
                                  return false;
                              }),
                          lhs_ptr.binding_sample_ptr_,
                          rhs_ptr.binding_sample_ptr_);
    }

    friend bool operator>(const SamplePtr& lhs_ptr, const SamplePtr& rhs_ptr) noexcept
    {
        return std::visit(score::cpp::overload(
                              [](const lola::SamplePtr& lhs, const lola::SamplePtr& rhs) noexcept -> bool {
                                  return lhs > rhs;
                              },
                              [](const auto&, const auto&) noexcept -> bool {
                                  return false;
                              }),
                          lhs_ptr.binding_sample_ptr_,
                          rhs_ptr.binding_sample_ptr_);
    }
    explicit operator bool() const noexcept
    {
        return std::holds_alternative<score::cpp::blank>(binding_sample_ptr_) == false;
    }

    void Swap(SamplePtr& other) noexcept
    {
        // Search for custom swap functions via ADL, and use std::swap if none are found.
        using std::swap;

        swap(binding_sample_ptr_, other.binding_sample_ptr_);
        swap(reference_guard_, other.reference_guard_);
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
        swap(e2e_result_, other.e2e_result_);
#endif
    }

    /// \brief Swaps the managed objects of *this and another SamplePtr object other, even if other has a
    /// different SampleType. This is safe because the underlying binding_sample_ptr_/reference_guard_ members have
    /// identical types across all SamplePtr<X> instantiations (the binding layer is fully type-erased).
    template <typename OtherSampleType>
    void Swap(SamplePtr<OtherSampleType>& other) noexcept
    {
        // Search for custom swap functions via ADL, and use std::swap if none are found.
        using std::swap;
        swap(binding_sample_ptr_, other.binding_sample_ptr_);
        swap(reference_guard_, other.reference_guard_);
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
        swap(e2e_result_, other.e2e_result_);
#endif
    }

    void Reset(SamplePtr other = nullptr) noexcept
    {
        Swap(other);
    }

  private:
    template <typename BindingSamplePtrType>
    explicit SamplePtr(BindingSamplePtrType&& binding_sample_ptr)
        : binding_sample_ptr_{std::forward<BindingSamplePtrType>(binding_sample_ptr)}, reference_guard_{}
    {
    }

    std::variant<score::cpp::blank, lola::SamplePtr, mock_binding::SamplePtr> binding_sample_ptr_;
    SampleReferenceGuard reference_guard_;
#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
    e2e::E2EResult e2e_result_{};

    /// \brief Completes the E2E result of this sample with the historical_health and summary, which are only known
    ///        once the binding-independent layer (ProxyEventBase) has processed the sample.
    /// \details This can't be passed to the SamplePtr constructor instead: the constructor runs inside the binding
    ///          (see ProxyEventBinding::MakeSamplePtr), which only knows about this single sample and therefore can
    ///          only supply the raw per-sample outcome (data_integrity, sequence). historical_health depends on the
    ///          binding-independent #health_tracker_ state across multiple samples (see e2e::HealthTracker), and
    ///          summary is derived from both - neither is available to the binding at construction time. So the
    ///          result can only be completed afterwards, via this setter, once the SamplePtr has been handed back to
    ///          ProxyEventBase.
    // TODO (Ticket-TBD): SetE2EResult() overwrites the DataIntegrityStatus/SequenceStatus already stored in
    // e2e_result_ even though it only needs to set historical_health/summary. Introduce a dedicated binding-
    // independent outcome struct (e.g. containing only historical_health and summary) and change this setter to
    // take that instead of a full E2EResult, so it can no longer clobber fields it doesn't own.  The E2EResult type
    // itself must stay unchanged (already approved design, see
    // score/mw/com/design/e2e_protection/mw_com_e2e_binding.md).
    void SetE2EResult(const e2e::E2EResult result)
    {
        e2e_result_ = result;
    }
#endif

    // Suppress "AUTOSAR C++14 A11-3-1", The rule states: "Friend declarations shall not be used".
    // Design decision: needed so that the interim rebind ctor above can access the private members of a
    // differently-instantiated SamplePtr<OtherSampleType>. See the rebind ctor's doxygen comment for context.
    // coverity[autosar_cpp14_a11_3_1_violation]
    template <typename OtherSampleType>
    friend class SamplePtr;

    template <typename SamplePtrType>
    // Suppress "AUTOSAR C++14 A11-3-1", The rule states: "Friend declarations shall not be used".
    // Design decision: Friend class required to access private constructor.
    // This way more implementation details can be hidden from the user.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend SamplePtr<SamplePtrType> MakeFakeSamplePtr(std::unique_ptr<SamplePtrType> fake_sample_ptr);
};

template <typename SampleType>
// Suppress "AUTOSAR C++14 A13-5-5", The rule states: "Comparison operators shall be non-member functions with identical
// parameter types and noexcept.". There is no functional reason behind, and SamplePtr has an internal semantic to be
// compared to nullptr.
// coverity[autosar_cpp14_a13_5_5_violation]
bool operator==(std::nullptr_t /* ptr */, const SamplePtr<SampleType>& ptr) noexcept
{
    return !static_cast<bool>(ptr);
}

template <typename SampleType>
// coverity[autosar_cpp14_a13_5_5_violation]
bool operator==(const SamplePtr<SampleType>& ptr, std::nullptr_t /* ptr */) noexcept
{
    return nullptr == ptr;
}

template <typename SampleType>
// coverity[autosar_cpp14_a13_5_5_violation]
bool operator!=(std::nullptr_t /* ptr */, const SamplePtr<SampleType>& ptr) noexcept
{
    return !(nullptr == ptr);
}

template <typename SampleType>
// coverity[autosar_cpp14_a13_5_5_violation]
bool operator!=(const SamplePtr<SampleType>& ptr, std::nullptr_t /* ptr */) noexcept
{
    return nullptr != ptr;
}

template <typename SampleType>
void swap(SamplePtr<SampleType>& lhs, SamplePtr<SampleType>& rhs) noexcept
{
    lhs.Swap(rhs);
}

/// \brief Creates a binding agnostic, type-erased SamplePtr<void> referencing the same underlying sample as the
/// given SampleAllocateePtr<void>.
///
/// \details This is used on the skeleton side (e.g. by tracing) to obtain a read-only, type-erased handle to a
/// sample that is currently being sent via a SampleAllocateePtr, without transferring ownership of the
/// SampleAllocateePtr itself. Such a SamplePtr gets then "freed" from a trace-done-callback of the trace library (GTL).
/// For the LoLa binding, this additionally references the underlying event slot
/// (mirroring what happens for samples received via a proxy) so that the slot remains valid for as long as the
/// returned SamplePtr<void> is alive.
///
/// \param sample_allocatee_ptr The SampleAllocateePtr from which the type-erased SamplePtr shall be created. Must not
///                             be blank/default constructed, otherwise this function will terminate.
/// \return type-erased SamplePtr<void> referencing the same underlying sample as \p sample_allocatee_ptr.
SamplePtr<void> CreateSamplePtrFromSampleAllocateePtr(SampleAllocateePtr<void>& sample_allocatee_ptr);

}  // namespace score::mw::com::impl

#endif  // SCORE_MW_COM_IMPL_PLUMBING_SAMPLE_PTR_H
