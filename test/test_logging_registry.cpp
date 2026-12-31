// Copyright 2026 Fumiya Ohnishi
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <thread>
#include <vector>

#include "./allocator_testing_utils.h"
#include "rcutils/error_handling.h"
#include "rcutils/logging.h"
#include "rcutils/logging_macros.h"

// Registrations last for the whole process, so each test uses its own base name.
static std::vector<std::string> get_names(const char * base_logger_name)
{
  auto names = rcutils_get_zero_initialized_string_array();
  EXPECT_EQ(
    RCUTILS_RET_OK,
    rcutils_logging_get_logger_names(base_logger_name, rcutils_get_default_allocator(), &names));
  std::vector<std::string> result(names.data, names.data + names.size);
  EXPECT_EQ(RCUTILS_RET_OK, rcutils_string_array_fini(&names));
  return result;
}

TEST(TestLoggingRegistry, base_name_selects_itself_and_its_descendants)
{
  for (const char * name : {
    "hierarchy.z", "hierarchyx", "hierarchy.a.deep", "hierarchy", "hierarchy.a", "hierarchy.a"})
  {
    ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger(name));
  }
  EXPECT_EQ(
    std::vector<std::string>({"hierarchy", "hierarchy.a", "hierarchy.a.deep", "hierarchy.z"}),
    get_names("hierarchy"));
  EXPECT_EQ(
    std::vector<std::string>({"hierarchy.a", "hierarchy.a.deep"}), get_names("hierarchy.a"));
  EXPECT_TRUE(get_names("hierarchy.absent").empty());
}

TEST(TestLoggingRegistry, null_base_name_selects_all_names)
{
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("all.b"));
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("all.a"));
  // The default logger is accepted, but not listed.
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger(""));
  const auto names = get_names(nullptr);
  EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
  EXPECT_EQ(1, std::count(names.begin(), names.end(), "all.a"));
  EXPECT_EQ(1, std::count(names.begin(), names.end(), "all.b"));
  EXPECT_EQ(0, std::count(names.begin(), names.end(), ""));
}

TEST(TestLoggingRegistry, registration_is_independent_of_severity_levels)
{
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_initialize());
  ASSERT_EQ(
    RCUTILS_RET_OK,
    rcutils_logging_set_logger_level("levels.configured", RCUTILS_LOG_SEVERITY_WARN));
  RCUTILS_LOG_DEBUG_NAMED("levels.logged", "not registered");
  EXPECT_TRUE(get_names("levels").empty());

  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("levels.registered"));
  EXPECT_EQ(RCUTILS_LOG_SEVERITY_UNSET, rcutils_logging_get_logger_level("levels.registered"));
  EXPECT_EQ(RCUTILS_RET_OK, rcutils_logging_shutdown());
}

TEST(TestLoggingRegistry, registrations_survive_shutdown)
{
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_initialize());
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("lifetime.before"));
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_shutdown());

  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("lifetime.after"));
  EXPECT_EQ(
    std::vector<std::string>({"lifetime.after", "lifetime.before"}), get_names("lifetime"));
  // The registration may have initialized the logging system again.
  EXPECT_EQ(RCUTILS_RET_OK, rcutils_logging_shutdown());
}

TEST(TestLoggingRegistry, invalid_arguments)
{
  auto allocator = rcutils_get_default_allocator();
  auto names = rcutils_get_zero_initialized_string_array();

  EXPECT_EQ(RCUTILS_RET_INVALID_ARGUMENT, rcutils_logging_register_logger(nullptr));
  rcutils_reset_error();
  EXPECT_EQ(RCUTILS_RET_INVALID_ARGUMENT, rcutils_logging_get_logger_names("", allocator, &names));
  rcutils_reset_error();
  EXPECT_EQ(
    RCUTILS_RET_INVALID_ARGUMENT, rcutils_logging_get_logger_names(nullptr, allocator, nullptr));
  rcutils_reset_error();
  EXPECT_EQ(
    RCUTILS_RET_INVALID_ARGUMENT,
    rcutils_logging_get_logger_names(nullptr, rcutils_get_zero_initialized_allocator(), &names));
  rcutils_reset_error();

  // The output must be zero initialized.
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_string_array_init(&names, 1, &allocator));
  EXPECT_EQ(
    RCUTILS_RET_INVALID_ARGUMENT, rcutils_logging_get_logger_names(nullptr, allocator, &names));
  rcutils_reset_error();
  EXPECT_EQ(1u, names.size);
  EXPECT_EQ(RCUTILS_RET_OK, rcutils_string_array_fini(&names));
}

TEST(TestLoggingRegistry, allocation_failure_leaves_the_output_unchanged)
{
  ASSERT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("failure.a"));
  auto names = rcutils_get_zero_initialized_string_array();
  EXPECT_EQ(
    RCUTILS_RET_BAD_ALLOC,
    rcutils_logging_get_logger_names("failure", get_failing_allocator(), &names));
  rcutils_reset_error();
  EXPECT_EQ(nullptr, names.data);
  EXPECT_EQ(0u, names.size);
}

TEST(TestLoggingRegistry, concurrent_registration)
{
  std::vector<std::thread> threads;
  for (int worker = 0; worker < 4; ++worker) {
    threads.emplace_back(
      [worker]() {
        for (int i = 0; i < 50; ++i) {
          const std::string name =
          "concurrent." + std::to_string(worker) + "." + std::to_string(i);
          EXPECT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger(name.c_str()));
          EXPECT_EQ(RCUTILS_RET_OK, rcutils_logging_register_logger("concurrent.shared"));
          const auto names = get_names("concurrent");
          EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
        }
      });
  }
  for (auto & thread : threads) {
    thread.join();
  }
  EXPECT_EQ(201u, get_names("concurrent").size());
}
