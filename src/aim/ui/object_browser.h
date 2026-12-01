#pragma once

#include <memory>
#include <optional>
#include <string>

#include "aim/common/object_type.h"

namespace aim {

class Application;

float GetDefaultObjectBrowserWidth();

class ObjectBrowser {
 public:
  virtual ~ObjectBrowser() {}

  struct Result {
    std::optional<std::string> selected_object_name{};
    std::optional<std::string> copy_object_name{};
    std::optional<std::string> edit_object_name{};
  };

  virtual void Draw(Result* result) = 0;
};

std::unique_ptr<ObjectBrowser> CreateObjectBrowser(ObjectType type, bool is_selector = false);

void DrawStarButton(ObjectType type, const std::string& name, Application& app);

}  // namespace aim
