// SPDX-License-Identifier: MPL-2.0
#include "test_input.h"
namespace test_input {
Queue& queue() {
    static Queue q;
    return q;
}
}  // namespace test_input
