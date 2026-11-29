#pragma once

#include <functional>
#include <optional>

namespace aim {

// Provides an interface to read and update a float field in a proto (or an actual float). This
// allows passing fields within a proto to generic custom ImGui inputs and other utilities.
// Instances of this type are typically created with the PROTO_FLOAT_FIELD, PROTO_INT_FIELD macros.
template <typename T>
struct Field {
  Field(std::function<T()> get,
        std::function<void(T)> set,
        std::function<void()> clear,
        std::function<bool()> has)
      : get(std::move(get)), set(std::move(set)), clear(std::move(clear)), has(std::move(has)) {}

  std::function<T()> get;
  std::function<void(T)> set;
  std::function<void()> clear;
  std::function<bool()> has;
};

template <typename T, typename InstanceType>
Field<T> CreateField(InstanceType* instance,
                     std::function<T(InstanceType*)> get,
                     std::function<void(InstanceType*, T)> set,
                     std::function<void(InstanceType*)> clear,
                     std::function<bool(InstanceType*)> has) {
  return Field<T>(std::bind_front(get, instance),
                  std::bind_front(set, instance),
                  std::bind_front(clear, instance),
                  std::bind_front(has, instance));
}

static Field<float> MultiplyField(Field<float> unscaled, float multiplier) {
  std::function<float()> get = [=]() { return unscaled.get() * multiplier; };
  std::function<void(float)> set = [=](float value) { unscaled.set(value / multiplier); };
  return Field<float>(get, set, unscaled.clear, unscaled.has);
}

static Field<float> CreateOptionalFloatField(std::optional<float>* optional_value) {
  std::function<float()> get = [=]() {
    return optional_value->has_value() ? *(*optional_value) : 0;
  };
  std::function<void(float)> set = [=](float value) { *optional_value = value; };
  std::function<void()> clear = [=]() { *optional_value = {}; };
  std::function<bool()> has = [=]() { return optional_value->has_value(); };
  return Field<float>(get, set, clear, has);
}

static Field<float> CreateFloatField(float* value) {
  std::function<float()> get = [=]() { return *value; };
  std::function<void(float)> set = [=](float new_value) { *value = new_value; };
  std::function<void()> clear = [=]() { *value = 0; };
  std::function<bool()> has = [=]() { return true; };
  return Field<float>(get, set, clear, has);
}

static Field<int> CreateIntField(int* value) {
  std::function<int()> get = [=]() { return *value; };
  std::function<void(int)> set = [=](int new_value) { *value = new_value; };
  std::function<void()> clear = [=]() { *value = 0; };
  std::function<bool()> has = [=]() { return true; };
  return Field<int>(get, set, clear, has);
}

static Field<bool> CreateBoolField(bool* value) {
  std::function<bool()> has = []() { return true; };
  std::function<void()> clear = [=]() {};
  std::function<bool()> get = [=]() { return *value; };
  std::function<void(bool)> set = [=](bool set_value) { *value = set_value; };
  return Field<bool>(get, set, clear, has);
}

template <typename T>
Field<bool> CreateBoolField(T* instance,
                            std::function<bool(T*)> get,
                            std::function<void(T*, bool)> set) {
  std::function<bool()> has = []() { return true; };
  std::function<void()> clear = [=]() {};
  return Field<bool>(std::bind_front(get, instance), std::bind_front(set, instance), clear, has);
}

// Reverses the meaning of true and false for the field.
static Field<bool> InvertBoolField(Field<bool> base_field) {
  std::function<bool()> get = [=]() { return !base_field.get(); };
  std::function<void(bool)> set = [=](bool value) { base_field.set(!value); };
  return Field<bool>(get, set, base_field.clear, base_field.has);
}

#define PROTO_FIELD(T, ProtoClass, instance, field_name)           \
  aim::CreateField<T, ProtoClass>(instance,                        \
                                  &ProtoClass::field_name,         \
                                  &ProtoClass::set_##field_name,   \
                                  &ProtoClass::clear_##field_name, \
                                  &ProtoClass::has_##field_name)

#define PROTO_FLOAT_FIELD(ProtoClass, instance, field_name) \
  PROTO_FIELD(float, ProtoClass, instance, field_name)

#define PROTO_INT_FIELD(ProtoClass, instance, field_name) \
  PROTO_FIELD(int, ProtoClass, instance, field_name)

#define PROTO_STRING_FIELD(ProtoClass, instance, field_name) \
  PROTO_FIELD(std::string, ProtoClass, instance, field_name)

#define PROTO_BOOL_FIELD(ProtoClass, instance, field_name) \
  aim::CreateBoolField<ProtoClass>(instance, &ProtoClass::field_name, &ProtoClass::set_##field_name)

// A float field that is displayed multiplied by 100. i.e. real value is 0.5 but
// shows 50%
#define PROTO_PERCENT_FIELD(ProtoClass, instance, field_name) \
  MultiplyField(PROTO_FIELD(float, ProtoClass, instance, field_name), 100)

// Two Field instances for a jittered field typically found in the proto. This takes advantage of
// the convention that the fields are together in the proto with the same name except the additional
// _jitter suffix.
// Create instances with PROTO_JITTERED_FIELD.
template <typename T>
struct JitteredField {
  JitteredField(Field<T> value, Field<T> jitter) : value(value), jitter(jitter) {}

  Field<T> value;
  Field<T> jitter;
};

#define PROTO_JITTERED_FIELD(ProtoClass, instance, field_name)              \
  JitteredField<float>(PROTO_FLOAT_FIELD(ProtoClass, instance, field_name), \
                       PROTO_FLOAT_FIELD(ProtoClass, instance, field_name##_jitter))

// Similar to Field but for Messages within a proto. The main difference is exposing the
// mutable_foo() method on the proto in a generic way. Use PROTO_PTR_FIELD macro to create
// instances.
template <typename T>
struct PtrField {
  PtrField(std::function<T()> get,
           std::function<T*()> get_mutable,
           std::function<void()> clear,
           std::function<bool()> has)
      : get(std::move(get)),
        get_mutable(std::move(get_mutable)),
        clear(std::move(clear)),
        has(std::move(has)) {}

  std::function<T()> get;
  std::function<T*()> get_mutable;
  std::function<void()> clear;
  std::function<bool()> has;
};

template <typename T, typename ProtoType>
PtrField<T> CreatePtrField(ProtoType* instance,
                           std::function<T(ProtoType*)> get,
                           std::function<T*(ProtoType*)> get_mutable,
                           std::function<void(ProtoType*)> clear,
                           std::function<bool(ProtoType*)> has) {
  return PtrField<T>(std::bind_front(get, instance),
                     std::bind_front(get_mutable, instance),
                     std::bind_front(clear, instance),
                     std::bind_front(has, instance));
}

#define PROTO_PTR_FIELD(T, ProtoClass, instance, field_name)            \
  aim::CreatePtrField<T, ProtoClass>(instance,                          \
                                     &ProtoClass::field_name,           \
                                     &ProtoClass::mutable_##field_name, \
                                     &ProtoClass::clear_##field_name,   \
                                     &ProtoClass::has_##field_name)

}  // namespace aim
