#include <csignal>
#include <cstdlib>
#include <cstring>
#include <pqrs/osx/autorelease_pool.hpp>
#include <pqrs/osx/iokit_hid_event_system_client.hpp>
#include <pqrs/osx/iokit_service_monitor.hpp>
#include <pthread.h>

int main() {
  // Worker threads inherit this mask. Handle SIGINT on the main thread so
  // shutdown can safely wait for callbacks and release the monitor.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  if (const auto error = pthread_sigmask(SIG_BLOCK, &signals, nullptr); error != 0) {
    std::cerr << "pthread_sigmask failed: " << std::strerror(error) << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << "Type control-c to quit." << std::endl;

  auto time_source = std::make_shared<pqrs::dispatcher::hardware_time_source>();
  auto dispatcher = std::make_shared<pqrs::dispatcher::dispatcher>(
      time_source,
      pqrs::osx::autorelease_pool::execute_with_autorelease_pool);
  pqrs::osx::iokit_service_monitor::initialize_shared_run_loop_thread(
      pqrs::cf::run_loop_thread::failure_policy::abort);

  pqrs::osx::iokit_hid_event_system_client client;

  int wait_error = 0;
  if (auto matching_dictionary = IOServiceNameMatching(
          "AppleUserHIDEventDriver" // Generic devices
          // "AppleHIDKeyboardEventDriverV2" // Apple Internal Keyboard / Trackpad
          // "IOHIDEventDriver"
          )) {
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

    const auto on_termination = [&client](auto registry_entry_id) {
      std::cout << "service_terminated registry_entry_id: 0x" << std::hex << registry_entry_id << std::dec << std::endl;
      client.reload_service_clients();
    };

    auto service_monitor = pqrs::osx::iokit_service_monitor::make(dispatcher,
                                                                  matching_dictionary,
                                                                  {
                                                                      .service_matched = on_match,
                                                                      .service_terminated = on_termination,
                                                                      .error_occurred = on_error,
                                                                  });
    CFRelease(matching_dictionary);
    if (!service_monitor) {
      std::cerr << "Failed to create the IOKit service monitor." << std::endl;
      dispatcher->terminate();
      pqrs::osx::iokit_service_monitor::terminate_shared_run_loop_thread();
      return 1;
    }

    int received_signal = 0;
    wait_error = sigwait(&signals, &received_signal);
    if (wait_error != 0) {
      std::cerr << "sigwait failed: " << std::strerror(wait_error) << std::endl;
    }

    service_monitor.reset();
  }

  dispatcher->terminate();
  dispatcher = nullptr;
  pqrs::osx::iokit_service_monitor::terminate_shared_run_loop_thread();

  std::cout << "finished" << std::endl;

  return wait_error == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
