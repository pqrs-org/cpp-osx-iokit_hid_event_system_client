#include <pqrs/thread_wait.hpp>
#include <csignal>
#include <pqrs/osx/autorelease_pool.hpp>
#include <pqrs/osx/iokit_hid_event_system_client.hpp>
#include <pqrs/osx/iokit_service_monitor.hpp>

namespace {
auto global_wait = pqrs::make_thread_wait();
}

int main() {
  std::signal(SIGINT, [](int) {
    global_wait->notify();
  });

  std::cout << "Type control-c to quit." << std::endl;

  auto time_source = std::make_shared<pqrs::dispatcher::hardware_time_source>();
  auto dispatcher = std::make_shared<pqrs::dispatcher::dispatcher>(
      time_source,
      pqrs::osx::autorelease_pool::execute_with_autorelease_pool);
  auto run_loop_thread = std::make_shared<pqrs::cf::run_loop_thread>(
      pqrs::cf::run_loop_thread::failure_policy::abort,
      pqrs::osx::autorelease_pool::execute_with_autorelease_pool);

  pqrs::osx::iokit_hid_event_system_client client;

  if (auto matching_dictionary = IOServiceNameMatching(
          "AppleUserHIDEventDriver" // Generic devices
          // "AppleHIDKeyboardEventDriverV2" // Apple Internal Keyboard / Trackpad
          // "IOHIDEventDriver"
          )) {
    auto service_monitor = pqrs::osx::iokit_service_monitor::make(dispatcher,
                                                                  run_loop_thread,
                                                                  matching_dictionary);
    CFRelease(matching_dictionary);
    if (!service_monitor) {
      std::cerr << "Failed to create the IOKit service monitor." << std::endl;
      run_loop_thread->terminate();
      dispatcher->terminate();
      return 1;
    }

    const auto on_match = [&client](auto&& registry_entry_id, auto&& service_ptr) {
      std::cout << "service_matched registry_entry_id: 0x" << std::hex << registry_entry_id << std::dec << std::endl;

      client.reload_service_clients();

      pqrs::osx::iokit_registry_entry entry(service_ptr);

      if (auto vendor_id = entry.find_int64_property(CFSTR("VendorID"))) {
        std::cout << "    vendor_id " << *vendor_id << std::endl;
      }

      if (auto product_id = entry.find_int64_property(CFSTR("ProductID"))) {
        std::cout << "    product_id " << *product_id << std::endl;
      }

      if (auto manufacturer = entry.find_string_property(CFSTR("Manufacturer"))) {
        std::cout << "    manufacturer " << *manufacturer << std::endl;
      }

      if (auto product = entry.find_string_property(CFSTR("Product"))) {
        std::cout << "    product " << *product << std::endl;
      }

      if (auto serial_number = entry.find_string_property(CFSTR("SerialNumber"))) {
        std::cout << "    serial_number " << *serial_number << std::endl;
      }

      if (auto value = client.get_initial_key_repeat(registry_entry_id)) {
        std::cout << "    initial_key_repeat " << *value << std::endl;
      }

      if (auto value = client.get_key_repeat(registry_entry_id)) {
        std::cout << "    key_repeat " << *value << std::endl;
      }

      if (auto value = client.get_caps_lock_delay_override(registry_entry_id)) {
        std::cout << "    caps_lock_delay_override " << *value << std::endl;
      }

      client.set_caps_lock_delay_override(registry_entry_id, 0);
    };

    const auto on_error = [](auto&& message, auto&& kern_return) {
      std::cerr << "error_occurred " << message << " " << kern_return << std::endl;
    };

    auto subscription = service_monitor->connect({
        .service_matched = on_match,
        .error_occurred = on_error,
    });

    service_monitor->async_start();

    global_wait->wait_notice();

    auto shutdown = pqrs::make_thread_wait();
    service_monitor->async_shutdown([shutdown] {
      shutdown->notify();
    });
    shutdown->wait_notice();

  }

  run_loop_thread->terminate();
  run_loop_thread = nullptr;

  dispatcher->terminate();
  dispatcher = nullptr;

  std::cout << "finished" << std::endl;

  return 0;
}
