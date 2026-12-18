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
#ifndef SCORE_MW_COM_IMPL_METHODS_PROXY_METHOD_H
#define SCORE_MW_COM_IMPL_METHODS_PROXY_METHOD_H

#include "score/mw/com/impl/bindings/lola/proxy.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/method_type.h"
#include "score/mw/com/impl/methods/method_signature_element_ptr.h"
#include "score/mw/com/impl/methods/proxy_method_base.h"
#include "score/mw/com/impl/methods/proxy_method_binding.h"
#include "score/mw/com/impl/plumbing/proxy_method_binding_factory.h"
#include "score/mw/com/impl/proxy_base.h"
#include "score/mw/com/impl/proxy_binding.h"
#include "score/mw/com/impl/util/type_erased_storage.h"

#include "score/containers/dynamic_array.h"
#include "score/memory/data_type_size_info.h"
#include "score/mw/log/logging.h"
#include "score/result/result.h"

#include <score/assert.hpp>
#include <score/span.hpp>
#include <score/stop_token.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

namespace score::mw::com::impl
{

/// \brief Primary template of ProxyMethod. This is the "catch all" case for ProxyMethod class template instantiation.
/// \details This template only exists to provide a static_assert, that gives a meaningful error message, when
/// ProxyMethod is instantiated with an unsupported signature type.
template <typename Signature>
class ProxyMethod
{
    static_assert(
        sizeof(Signature) == 0,
        "ProxyMethod can only be instantiated with a function signature, e.g., ProxyMethod<void(int, double)>. "
        "You tried to use an unsupported signature type.");
};

/// \brief View on ProxyMethod to provide access to internal type-erased type information.
template <typename ReturnType, typename... ArgTypes>
class ProxyMethodView
{
  public:
    explicit ProxyMethodView(ProxyMethod<ReturnType(ArgTypes...)>& proxy_method) : proxy_method_{proxy_method} {}

    std::optional<memory::DataTypeSizeInfo> GetTypeErasedReturnType() const noexcept
    {
        return proxy_method_.type_erased_return_type_;
    }

    std::optional<memory::DataTypeSizeInfo> GetTypeErasedInArgs() const noexcept
    {
        return proxy_method_.type_erased_in_args_;
    }

  private:
    ProxyMethod<ReturnType(ArgTypes...)>& proxy_method_;
};

namespace detail
{

/// \brief Determines the next available queue slot in the case of a method call with in-args, where it needs to be
/// checked, whether MethodInArgPtr arguments are still active.
/// \return If there is an available queue slot, returns its index. Otherwise, returns ComErrc::kCallQueueFull.
template <typename... ArgTypes>
score::Result<std::size_t> DetermineNextAvailableQueueSlot(
    containers::DynamicArray<std::array<bool, sizeof...(ArgTypes)>>& in_arg_ptr_flags,
    containers::DynamicArray<bool>& return_type_ptr_flags)
{
    // Find an index, where both are_in_arg_ptrs_active_ and is_return_type_ptr_active_ are inactive
    for (std::size_t i = 0U; i < in_arg_ptr_flags.size(); ++i)
    {
        bool all_inactive = std::none_of(in_arg_ptr_flags[i].begin(), in_arg_ptr_flags[i].end(), [](bool active) {
            return active;
        });
        if (all_inactive && (!return_type_ptr_flags[i]))
        {
            // Found an available slot
            return i;
        }
    }
    return score::MakeUnexpected(ComErrc::kCallQueueFull);
}

/// \brief Determines the next available queue slot in the case of a method call without in-args, where only the
/// return type pointer needs to be checked.
/// \return If there is an available queue slot, returns its index. Otherwise, returns ComErrc::kCallQueueFull.
score::Result<std::size_t> DetermineNextAvailableQueueSlot(containers::DynamicArray<bool>& return_type_ptr_flags);

/// \brief Creates a tuple of MethodInArgPtr for the given argument types from the given tuple of raw pointers.
/// \tparam I Compile-time index sequence for the argument types.
/// \param ptrs Tuple of raw pointers to the argument values.
/// \param in_arg_ptr_flags Dynamic array of in-argument pointer active flags.
/// \param queue_index Queue index to be set in each MethodInArgPtr.
/// \return Tuple of MethodInArgPtr for each argument type.
template <typename... ArgTypes, std::size_t... I>
std::tuple<impl::MethodInArgPtr<ArgTypes>...> CreateMethodInArgPtrTuple(
    const std::tuple<ArgTypes*...>& ptrs,
    containers::DynamicArray<std::array<bool, sizeof...(ArgTypes)>>& in_arg_ptr_flags,
    std::size_t queue_index,
    std::index_sequence<I...>)
{
    return std::make_tuple(
        MethodInArgPtr<ArgTypes>(*(std::get<I>(ptrs)), in_arg_ptr_flags[queue_index][I], queue_index)...);
}

/// \brief Allocates in-argument storage for a ProxyMethod with in-arguments. Helper method used by all ProxyMethod
/// template specializations with in-arguments.
/// \details Asserts, that the binding successfully allocated the in-argument storage, if we determined an available
/// queue slot on the binding independent level.
/// \return either a tuple of MethodInArgPtr for each argument type or an error code ComErrc::kCallQueueFull
template <typename... ArgTypes>
score::Result<std::tuple<impl::MethodInArgPtr<ArgTypes>...>> AllocateImpl(
    ProxyMethodBinding& binding,
    containers::DynamicArray<std::array<bool, sizeof...(ArgTypes)>>& in_arg_ptr_flags,
    containers::DynamicArray<bool>& return_type_ptr_flags)
{
    auto available_queue_slot = DetermineNextAvailableQueueSlot<ArgTypes...>(in_arg_ptr_flags, return_type_ptr_flags);
    if (!available_queue_slot.has_value())
    {
        return Unexpected(available_queue_slot.error());
    }
    const std::size_t queue_index = available_queue_slot.value();
    auto allocated_in_args_storage = binding.GetInArgsBuffer(queue_index);
    if (!allocated_in_args_storage.has_value())
    {
        return Unexpected(allocated_in_args_storage.error());
    }
    const auto deserialized_arg_pointers = impl::DeserializeArgs<ArgTypes...>(allocated_in_args_storage.value());
    auto method_in_arg_ptr_tuple = CreateMethodInArgPtrTuple(
        deserialized_arg_pointers, in_arg_ptr_flags, queue_index, std::make_index_sequence<sizeof...(ArgTypes)>());

    return score::Result<std::tuple<score::mw::com::impl::MethodInArgPtr<ArgTypes>...>>(
        std::move(method_in_arg_ptr_tuple));
}

template <typename T>
void InitializeArg(void* arg_pointer, ProxyBinding& proxy_binding)
{
    if constexpr (std::is_constructible_v<T, const memory::shared::PolymorphicOffsetPtrAllocator<T>&>)
    {
        // Temporary workaround to support using types which dynamically allocate memory at runtime (SWP-269486). These
        // types must take a memory::shared::PolymorphicOffsetPtrAllocator<T> as the only argument in their constructor.
        // We need to propagate the shared memory resource from the lola binding to the constructor of the type so that
        // the dynamic memory allocation can be done in shared memory. This is a temporary workaround and is not public.
        auto* const lola_proxy_binding = dynamic_cast<lola::Proxy*>(&proxy_binding);
        SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(lola_proxy_binding != nullptr,
                                                    "ProxyBinding must be of type lola::Proxy, since ArgType is "
                                                    "constructible with a PolymorphicOffsetPtrAllocator");
        auto& methods_memory_resource = lola_proxy_binding->GetMethodMemoryResource();
        memory::shared::PolymorphicOffsetPtrAllocator<T> allocator{methods_memory_resource};
        score::cpp::ignore = new (arg_pointer) T{allocator};
    }
    else
    {
        score::cpp::ignore = new (arg_pointer) T{};
    }
}

/// \brief Initializes all InArgs by calling the default constructor for each argument.
///
/// This step is important to avoid undefined behaviour (interpreting uninitialized memory) and also to ensure that any
/// non-trivially constructible types are properly initialized.
///
/// \param proxy_binding proxy binding is handed over for an interim solution for support of "semi dynamic" in-arg
/// data-types. In case the data-type is using a PolymorphicOffsetPtrAllocator, we extract the corresponding
/// memory_resource from the proxy_binding (SWP-269486).
template <typename... ArgTypes>
Result<void> InitializeInArgs(ProxyBinding& proxy_binding, ProxyMethodBinding& binding, const std::size_t queue_size)
{
    for (std::size_t queue_index = 0U; queue_index < queue_size; ++queue_index)
    {
        auto allocated_in_args_storage = binding.GetInArgsBuffer(queue_index);
        if (!allocated_in_args_storage.has_value())
        {
            return Unexpected(allocated_in_args_storage.error());
        }
        const auto deserialized_arg_pointers = impl::DeserializeArgs<ArgTypes...>(allocated_in_args_storage.value());

        // std::apply takes a callable and a tuple. It calls the callable with the arguments from the unpacked tuple.
        // E.g. In this case, it will call the lambda, fn, with: `fn(get<0>(args), get<1>(args), ..., get<n>(args))`
        std::apply(
            [&proxy_binding](std::add_pointer_t<ArgTypes>... arg_pointers) {
                (InitializeArg<ArgTypes>(arg_pointers, proxy_binding), ...);
            },
            deserialized_arg_pointers);
    }
    return {};
}

/// \brief Initializes all Return values by calling the default constructor for each argument.
///
/// This step is important to avoid undefined behaviour (interpreting uninitialized memory) and also to ensure that any
/// non-trivially constructible types are properly initialized.
template <typename ReturnType>
Result<void> InitializeReturnValue(ProxyBinding& proxy_binding,
                                   ProxyMethodBinding& binding,
                                   const std::size_t queue_size)
{
    for (std::size_t queue_index = 0U; queue_index < queue_size; ++queue_index)
    {
        auto allocated_return_value_storage = binding.GetReturnValueBuffer(queue_index);
        if (!allocated_return_value_storage.has_value())
        {
            return Unexpected(allocated_return_value_storage.error());
        }
        InitializeArg<ReturnType>(allocated_return_value_storage->data(), proxy_binding);
    }
    return {};
}

/// \brief Checks, that all MethodInArgPtr arguments have the same queue_position_ and returns this common value.
/// \details Will assert/terminate, if the queue_position_ values differ.
/// \tparam MethodInArgPtrs Variadic template parameter pack for MethodInArgPtr types.
/// \param args MethodInArgPtr arguments to check.
/// \return The common queue_position_ value.
///
/// \remark We are not checking, whether the user handed over MethodInArgPtr from different ProxyMethod
/// instances. This would require more type information at runtime, which we don't have. Therefore, we just check,
/// that all queue_position_ values are the same.
template <typename... MethodInArgPtrs>
std::size_t GetCommonQueuePosition(const MethodInArgPtrs&... args)
{
    std::optional<std::size_t> expected_queue_position{};
    (([&expected_queue_position](const auto& method_in_arg_ptr) {
         if (!expected_queue_position.has_value())
         {
             expected_queue_position = method_in_arg_ptr.GetQueuePosition();
         }
         else
         {
             if (method_in_arg_ptr.GetQueuePosition() != expected_queue_position.value())
             {
                 SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(
                     false, "All MethodInArgPtr arguments must have the same queue_position_");
             }
         }
     })(args),
     ...);
    return expected_queue_position.value();
}

}  // namespace detail

/// \brief Partial specialization of ProxyMethod for function signatures with arguments and void return
/// \tparam ArgTypes argument types of the method
template <typename... ArgTypes>
class ProxyMethod<void(ArgTypes...)> final : public ProxyMethodBase
{
    template <typename R, typename... A>
    // Design decision: This friend class provides a view on the internals of ProxyMethod.
    // This enables us to hide unnecessary internals from the end-user.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend class ProxyMethodView;

  public:
    ProxyMethod(ProxyBase& proxy_base, std::string_view method_name) noexcept
        : ProxyMethodBase(method_name,
                          ProxyMethodBindingFactory::Create(proxy_base.GetHandle(),
                                                            ProxyBaseView{proxy_base}.GetBinding(),
                                                            method_name,
                                                            MethodType::kMethod,
                                                            type_erased_in_args_,
                                                            type_erased_return_type_),
                          MethodType::kMethod),
          are_in_arg_ptrs_active_(kCallQueueSize)
    {
        auto proxy_base_view = ProxyBaseView{proxy_base};
        proxy_base_view.RegisterMethod(method_name_, GetReferenceToMoveable());
    }

    ProxyMethod(std::string_view method_name, std::unique_ptr<ProxyMethodBinding> proxy_method_binding) noexcept
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kMethod),
          are_in_arg_ptrs_active_(kCallQueueSize)
    {
    }

    ~ProxyMethod() final = default;

    /// \brief A ProxyMethod shall not be copyable.
    ProxyMethod(const ProxyMethod&) = delete;
    ProxyMethod& operator=(const ProxyMethod&) = delete;

    /// \brief A ProxyMethod shall be moveable.
    ProxyMethod(ProxyMethod&&) noexcept = default;
    ProxyMethod& operator=(ProxyMethod&&) noexcept = default;

    Result<void> InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding) override;

    /// \brief Allocates the necessary storage for the argument values and the return value of a method call.
    /// \return On success, a tuple of MethodInArgPtr for each argument type is returned. On failure, an error code is
    /// returned.
    score::Result<std::tuple<impl::MethodInArgPtr<ArgTypes>...>> Allocate()
    {
        if (binding_ == nullptr)
        {
            score::mw::log::LogError("lola")
                << "ProxyMethod::Allocate: Binding is not initialized for method " << method_name_;
            return Unexpected(ComErrc::kMethodBindingDisabled);
        }
        return detail::AllocateImpl<ArgTypes...>(*binding_, are_in_arg_ptrs_active_, is_return_type_ptr_active_);
    };

    /// \brief This is the copying call-operator of ProxyMethod for a void ReturnType.
    /// \details This call-operator variant takes the argument values as references.
    score::Result<void> operator()(const ArgTypes&... args);

    /// \brief This is the zero-copy call-operator of ProxyMethod for a void ReturnType. It only exists if there is at
    /// least one argument.
    /// \details This call-operator variant takes the argument values as MethodInArgPtr, i.e. as pointers to the
    /// argument values, which have been allocated before via Allocate() call.
    score::Result<void> operator()(MethodInArgPtr<ArgTypes>... args);

  private:
    /// \brief Compile-time initialized memory::DataTypeSizeInfo for the argument types of this ProxyMethod.
    /// \details This is the only information about the argument types of this Proxy Method, which is available at
    /// runtime. It is handed down to the binding layer, which then does the type agnostic transport.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_in_args_ =
        CreateDataTypeSizeInfoFromTypes<ArgTypes...>();

    /// \brief Empty optional as in this class template specialization we do not have a return type.
    /// \details We still keep this member for interface consistency with the general ProxyMethod template
    /// specialization. The access via ProxyMethodView remains the same.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_return_type_{};

    /// \brief Outer dynamic array: one entry per call-queue position, inner array: one entry per argument.
    /// \details This array of arrays contains bool flags, which indicate, if the corresponding argument pointer
    /// passed to the zero-copy call-operator is active (true) or not (false).
    /// E.g. are_in_arg_ptrs_active_[0][2] == true means, that for the call-queue position 0, the 3rd argument
    /// pointer passed to the zero-copy call-operator is active.
    containers::DynamicArray<std::array<bool, sizeof...(ArgTypes)>> are_in_arg_ptrs_active_;
};

template <typename... ArgTypes>
score::Result<void> ProxyMethod<void(ArgTypes...)>::operator()(const ArgTypes&... args)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola") << "ProxyMethod::operator(): Binding is not initialized for method "
                                         << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    auto allocate_result = Allocate();
    if (!allocate_result.has_value())
    {
        return Unexpected(allocate_result.error());
    }
    auto& in_arg_ptr_tuple = allocate_result.value();

    // now copy the argument values into the allocated storage and call the other operator() taking MethodInArgPtr
    return std::apply(
        [&](auto&&... in_args_ptrs) {
            ((*(in_args_ptrs.get()) = args), ...);
            // attention: the explicit "this->" here was needed to make gcc8 happy! Without it, it crashed.
            return this->operator()(std::move(in_args_ptrs)...);
        },
        in_arg_ptr_tuple);
}

template <typename... ArgTypes>
score::Result<void> ProxyMethod<void(ArgTypes...)>::operator()(MethodInArgPtr<ArgTypes>... args)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola") << "ProxyMethod::operator(): Binding is not initialized for method "
                                         << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    auto queue_position = detail::GetCommonQueuePosition(args...);
    auto call_result = binding_->DoCall(queue_position);
    if (!call_result.has_value())
    {
        return Unexpected(call_result.error());
    }
    return {};
}

template <typename... ArgTypes>
Result<void> ProxyMethod<void(ArgTypes...)>::InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola")
            << "ProxyMethod::InitializeInArgsAndReturnValues: Binding is not initialized for method " << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    const auto init_in_args_result = detail::InitializeInArgs<ArgTypes...>(proxy_binding, *binding_, kCallQueueSize);
    if (!init_in_args_result.has_value())
    {
        return Unexpected(init_in_args_result.error());
    }
    return {};
}

template <typename, typename...>
class ProxyField;

/// \brief Partial specialization of ProxyMethod for function signatures with arguments and non-void return
/// \tparam ReturnType return type of the method
/// \tparam ArgTypes argument types of the method
template <typename ReturnType, typename... ArgTypes>
class ProxyMethod<ReturnType(ArgTypes...)> final : public ProxyMethodBase
{
    template <typename R, typename... A>
    // Design decision: This friend class provides a view on the internals of ProxyMethod.
    // This enables us to hide unnecessary internals from the end-user.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend class ProxyMethodView;

    // ProxyField needs to instantiate ProxyMethod via the private FieldOnlyConstructorEnabler tag.
    // coverity[autosar_cpp14_a11_3_1_violation]
    template <typename, typename...>
    friend class ProxyFieldImpl;

    struct FieldSetterConstructorEnabler
    {
    };

  public:
    ProxyMethod(ProxyBase& proxy_base, std::string_view method_name) noexcept
        : ProxyMethodBase(method_name,
                          ProxyMethodBindingFactory::Create(proxy_base.GetHandle(),
                                                            ProxyBaseView{proxy_base}.GetBinding(),
                                                            method_name,
                                                            MethodType::kMethod,
                                                            type_erased_in_args_,
                                                            type_erased_return_type_),
                          MethodType::kMethod),
          are_in_arg_ptrs_active_(kCallQueueSize)
    {
        auto proxy_base_view = ProxyBaseView{proxy_base};
        proxy_base_view.RegisterMethod(method_name_, GetReferenceToMoveable());
    }

    ProxyMethod(std::string_view method_name, std::unique_ptr<ProxyMethodBinding> proxy_method_binding) noexcept
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kMethod),
          are_in_arg_ptrs_active_(kCallQueueSize)
    {
    }

    ProxyMethod(std::string_view method_name,
                Result<std::unique_ptr<ProxyMethodBinding>> proxy_method_binding,
                FieldSetterConstructorEnabler) noexcept
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kSet),
          are_in_arg_ptrs_active_(kCallQueueSize)
    {
    }

    ~ProxyMethod() final = default;

    /// \brief A ProxyMethod shall not be copyable.
    ProxyMethod(const ProxyMethod&) = delete;
    ProxyMethod& operator=(const ProxyMethod&) = delete;

    /// \brief A ProxyMethod shall be moveable.
    ProxyMethod(ProxyMethod&&) noexcept = default;
    ProxyMethod& operator=(ProxyMethod&&) noexcept = default;

    Result<void> InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding) override;

    /// \brief Allocates the necessary storage for the argument values and the return value of a method call.
    /// \return On success, a tuple of MethodInArgPtr for each argument type is returned. On failure, an error code is
    /// returned.
    score::Result<std::tuple<impl::MethodInArgPtr<ArgTypes>...>> Allocate()
    {
        if (binding_ == nullptr)
        {
            score::mw::log::LogError("lola")
                << "ProxyMethod::Allocate: Binding is not initialized for method " << method_name_;
            return Unexpected(ComErrc::kMethodBindingDisabled);
        }
        return detail::AllocateImpl<ArgTypes...>(*binding_, are_in_arg_ptrs_active_, is_return_type_ptr_active_);
    };

    /// \brief This is the copying call-operator of ProxyMethod for a non-void ReturnType.
    /// \details This call-operator variant takes the argument values as references. It then internally calls Allocate()
    /// to get the needed storage for the arguments and return value and copies the arguments into the allocated
    /// storage.
    score::Result<MethodReturnTypePtr<ReturnType>> operator()(const ArgTypes&... args);

    /// \brief This is the zero-copy call-operator of ProxyMethod for a non-void ReturnType.
    /// \details This call-operator variant takes the argument values as MethodInArgPtr, i.e. as pointers to the
    /// argument values, which have been allocated before via Allocate() call.
    score::Result<MethodReturnTypePtr<ReturnType>> operator()(MethodInArgPtr<ArgTypes>... args);

  private:
    /// \brief Compile-time initialized memory::DataTypeSizeInfo for the argument types of this ProxyMethod.
    /// \details This is the only information about the argument types of this Proxy Method, which is available at
    /// runtime. It is handed down to the binding layer, which then does the type agnostic transport.
    /// \remark If there are no arguments, this is std::nullopt.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_in_args_ =
        CreateDataTypeSizeInfoFromTypes<ArgTypes...>();

    /// \brief Compile-time initialized memory::DataTypeSizeInfo for the return type of this ProxyMethod.
    /// \details This is the only information about the return type of this Proxy Method, which is available at
    /// runtime. It is handed down to the binding layer, which then does the type agnostic transport.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_return_type_ =
        CreateDataTypeSizeInfoFromTypes<ReturnType>();

    /// \brief Outer dynamic array: one entry per call-queue position, inner array: one entry per argument.
    /// \details This array of arrays contains bool flags, which indicate, if the corresponding argument pointer
    /// passed to the zero-copy call-operator is active (true) or not (false).
    /// E.g. are_in_arg_ptrs_active_[0][2] == true means, that for the call-queue position 0, the 3rd argument
    /// pointer passed to the zero-copy call-operator is active.
    containers::DynamicArray<std::array<bool, sizeof...(ArgTypes)>> are_in_arg_ptrs_active_;
};

template <typename ReturnType, typename... ArgTypes>
score::Result<MethodReturnTypePtr<ReturnType>> ProxyMethod<ReturnType(ArgTypes...)>::operator()(const ArgTypes&... args)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola") << "ProxyMethod::operator(): Binding is not initialized for method "
                                         << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    auto allocate_result = Allocate();
    if (!allocate_result.has_value())
    {
        return Unexpected(allocate_result.error());
    }
    auto& in_arg_ptr_tuple = allocate_result.value();

    // now copy the argument values into the allocated storage and call the other operator() taking MethodInArgPtr
    return std::apply(
        [this, &args...](auto&&... in_args_ptrs) {
            ((*(in_args_ptrs.get()) = args), ...);
            // attention: the explicit "this->" here was needed to make gcc8 happy! Without it, it crashed.
            return this->operator()(std::move(in_args_ptrs)...);
        },
        in_arg_ptr_tuple);
}

template <typename ReturnType, typename... ArgTypes>
score::Result<MethodReturnTypePtr<ReturnType>> ProxyMethod<ReturnType(ArgTypes...)>::operator()(
    MethodInArgPtr<ArgTypes>... args)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola") << "ProxyMethod::operator(): Binding is not initialized for method "
                                         << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    auto queue_position = detail::GetCommonQueuePosition(args...);
    auto allocated_return_type_storage = binding_->GetReturnValueBuffer(queue_position);
    if (!allocated_return_type_storage.has_value())
    {
        return Unexpected(allocated_return_type_storage.error());
    }
    auto call_result = binding_->DoCall(queue_position);
    if (!call_result.has_value())
    {
        return Unexpected(call_result.error());
    }

    // reinterpret_cast is fine because we are casting back to the original type of this type-erased buffer.
    // This object might be created by a different process but we require both processes to be compiled by the same
    // compiler and compiler options, thus we are sure that the data can be interpreted correctly.
    //  See ScoreReq.AoU SameCompilerSettingsForProviderAndConsumerSide
    //
    // Additionally, we require the types to be trivially copyable (see ScoreReq.AoU OnlyLoLaSupportedTypes).
    return MethodReturnTypePtr<ReturnType>{
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast]) see above
        *(reinterpret_cast<ReturnType*>(allocated_return_type_storage.value().data())),
        is_return_type_ptr_active_[queue_position],
        queue_position};
}

template <typename ReturnType, typename... ArgTypes>
Result<void> ProxyMethod<ReturnType(ArgTypes...)>::InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola")
            << "ProxyMethod::InitializeInArgsAndReturnValues: Binding is not initialized for method " << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    const auto init_in_args_result = detail::InitializeInArgs<ArgTypes...>(proxy_binding, *binding_, kCallQueueSize);
    if (!init_in_args_result.has_value())
    {
        return Unexpected(init_in_args_result.error());
    }

    const auto init_return_result = detail::InitializeReturnValue<ReturnType>(proxy_binding, *binding_, kCallQueueSize);
    if (!init_return_result.has_value())
    {
        return Unexpected(init_return_result.error());
    }
    return {};
}

template <typename, typename...>
class ProxyField;

/// \brief Partial specialization of ProxyMethod for function signatures with no arguments and non-void return
/// \tparam ReturnType return type of the method
template <typename ReturnType>
class ProxyMethod<ReturnType()> final : public ProxyMethodBase
{
    template <typename R, typename... A>
    // Design decision: This friend class provides a view on the internals of ProxyMethod.
    // This enables us to hide unnecessary internals from the end-user.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend class ProxyMethodView;

    // ProxyField needs to instantiate ProxyMethod via the private FieldOnlyConstructorEnabler tag.
    // coverity[autosar_cpp14_a11_3_1_violation]
    template <typename, typename...>
    friend class ProxyFieldImpl;

    struct FieldGetterConstructorEnabler
    {
    };

  public:
    ProxyMethod(ProxyBase& proxy_base, std::string_view method_name) noexcept
        : ProxyMethodBase(method_name,
                          ProxyMethodBindingFactory::Create(proxy_base.GetHandle(),
                                                            ProxyBaseView{proxy_base}.GetBinding(),
                                                            method_name,
                                                            MethodType::kMethod,
                                                            type_erased_in_args_,
                                                            type_erased_return_type_),
                          MethodType::kMethod)
    {
        auto proxy_base_view = ProxyBaseView{proxy_base};
        proxy_base_view.RegisterMethod(method_name_, GetReferenceToMoveable());
    }

    ProxyMethod(std::string_view method_name, std::unique_ptr<ProxyMethodBinding> proxy_method_binding) noexcept
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kMethod)
    {
    }

    ProxyMethod(std::string_view method_name,
                Result<std::unique_ptr<ProxyMethodBinding>> proxy_method_binding,
                FieldGetterConstructorEnabler) noexcept
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kGet)
    {
    }

    ~ProxyMethod() final = default;

    /// \brief A ProxyMethod shall not be copyable.
    ProxyMethod(const ProxyMethod&) = delete;
    ProxyMethod& operator=(const ProxyMethod&) = delete;

    /// \brief A ProxyMethod shall be moveable.
    ProxyMethod(ProxyMethod&&) noexcept = default;
    ProxyMethod& operator=(ProxyMethod&&) noexcept = default;

    Result<void> InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding) override;

    /// \brief This is the call-operator of ProxyMethod with no arguments for a non-void ReturnType.
    score::Result<MethodReturnTypePtr<ReturnType>> operator()();

  private:
    /// \brief Empty optional as in this class template specialization we do not have in-arguments.
    /// \details We still keep this member for interface consistency with the general ProxyMethod template
    /// specialization. The access via ProxyMethodView remains the same.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_in_args_{};

    /// \brief Compile-time initialized memory::DataTypeSizeInfo for the return type of this ProxyMethod.
    /// \details This is the only information about the return type of this Proxy Method, which is available at
    /// runtime. It is handed down to the binding layer, which then does the type agnostic transport.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_return_type_ =
        CreateDataTypeSizeInfoFromTypes<ReturnType>();
};

template <typename ReturnType>
score::Result<MethodReturnTypePtr<ReturnType>> ProxyMethod<ReturnType()>::operator()()
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola") << "ProxyMethod::operator(): Binding is not initialized for method "
                                         << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    auto queue_position_result = detail::DetermineNextAvailableQueueSlot(is_return_type_ptr_active_);
    if (!queue_position_result.has_value())
    {
        return Unexpected(queue_position_result.error());
    }

    const auto queue_position = queue_position_result.value();
    auto allocated_return_type_storage = binding_->GetReturnValueBuffer(queue_position);
    if (!allocated_return_type_storage.has_value())
    {
        return Unexpected(allocated_return_type_storage.error());
    }
    auto call_result = binding_->DoCall(queue_position);
    if (!call_result.has_value())
    {
        return Unexpected(call_result.error());
    }

    // reinterpret_cast is fine because we are casting back to the original type of this type-erased buffer.
    // This object might be created by a different process but we require both processes to be compiled by the same
    // compiler and compiler options, thus we are sure that the data can be interpreted correctly.
    //  See ScoreReq.AoU SameCompilerSettingsForProviderAndConsumerSide
    //
    // Additionally, we require the types to be trivially copyable (see ScoreReq.AoU OnlyLoLaSupportedTypes).
    return MethodReturnTypePtr<ReturnType>{
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast]) see above
        *(reinterpret_cast<ReturnType*>(allocated_return_type_storage.value().data())),
        is_return_type_ptr_active_[queue_position],
        queue_position};
}

template <typename ReturnType>
Result<void> ProxyMethod<ReturnType()>::InitializeInArgsAndReturnValues(ProxyBinding& proxy_binding)
{
    if (binding_ == nullptr)
    {
        score::mw::log::LogError("lola")
            << "ProxyMethod::InitializeInArgsAndReturnValues: Binding is not initialized for method " << method_name_;
        return Unexpected(ComErrc::kMethodBindingDisabled);
    }
    const auto init_return_result = detail::InitializeReturnValue<ReturnType>(proxy_binding, *binding_, kCallQueueSize);
    if (!init_return_result.has_value())
    {
        return Unexpected(init_return_result.error());
    }
    return {};
}

/// \brief Partial specialization of ProxyMethod for function signatures with no arguments and void return.
template <>
class ProxyMethod<void()> final : public ProxyMethodBase
{
    template <typename R, typename... A>
    // Design decision: This friend class provides a view on the internals of ProxyMethod.
    // This enables us to hide unnecessary internals from the end-user.
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend class ProxyMethodView;

  public:
    ProxyMethod(ProxyBase& proxy_base, std::string_view method_name)
        : ProxyMethodBase(method_name,
                          ProxyMethodBindingFactory::Create(proxy_base.GetHandle(),
                                                            ProxyBaseView{proxy_base}.GetBinding(),
                                                            method_name,
                                                            MethodType::kMethod,
                                                            type_erased_in_args_,
                                                            type_erased_return_type_),
                          MethodType::kMethod)
    {
        auto proxy_base_view = ProxyBaseView{proxy_base};
        proxy_base_view.RegisterMethod(method_name_, GetReferenceToMoveable());
    }

    ProxyMethod(std::string_view method_name, std::unique_ptr<ProxyMethodBinding> proxy_method_binding)
        : ProxyMethodBase(method_name, std::move(proxy_method_binding), MethodType::kMethod)
    {
    }

    ~ProxyMethod() final = default;

    /// \brief A ProxyMethod shall not be copyable.
    ProxyMethod(const ProxyMethod&) = delete;
    ProxyMethod& operator=(const ProxyMethod&) = delete;

    /// \brief A ProxyMethod shall be moveable.
    ProxyMethod(ProxyMethod&&) noexcept = default;
    ProxyMethod& operator=(ProxyMethod&&) noexcept = default;

    Result<void> InitializeInArgsAndReturnValues(ProxyBinding&) override
    {
        return {};
    }

    /// \brief This is the call-operator of ProxyMethod with no arguments and a void ReturnType.
    score::Result<void> operator()();

  private:
    /// \brief Empty optional as in this class template specialization we do not have in-arguments.
    /// \details We still keep this member for interface consistency with the general ProxyMethod template
    /// specialization. The access via ProxyMethodView remains the same.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_in_args_{};

    /// \brief Empty optional as in this class template specialization we do not have a return type.
    /// \details We still keep this member for interface consistency with the general ProxyMethod template
    /// specialization. The access via ProxyMethodView remains the same.
    static constexpr std::optional<memory::DataTypeSizeInfo> type_erased_return_type_{};
};

}  // namespace score::mw::com::impl

#endif  // SCORE_MW_COM_IMPL_METHODS_PROXY_METHOD_H
