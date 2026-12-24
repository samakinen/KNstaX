# A product with parts of its own

A pump whose datapoint type, interface object, storage and bus driver are not in
KNstaX. It is a project of its own that finds an *installed* KNstaX, so it can
use only what a product can use.

| File | What the product adds | How the stack takes it |
|---|---|---|
| [`pump_status_dpt.hpp`](pump_status_dpt.hpp) | Datapoint type 60001.001 | `DptType<Codec, 60001, 1>`, named by a port |
| [`pump_object.hpp`](pump_object.hpp) | Interface object of type 50001, with stored properties | `bindings.addInterfaceObject(object)` |
| [`ram_storage.hpp`](ram_storage.hpp) | Storage | `objects::setPersistenceFactory()` |
| [`wire_driver.hpp`](wire_driver.hpp) | TP1 bus driver | `physical::Tp1MediumBackend`, given to `startCommissionedProduct()` |
| [`product.hpp`](product.hpp) | The product definition | |

[`main.cpp`](main.cpp) plays the rest of the bus. It assigns the individual
address, sends a command, reads and writes properties as a service tool does,
restarts the device, and checks each answer and what is still there afterwards.

```bash
cmake -S . -B build -DBUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build -j && cmake --install build

cmake -S examples/custom_product -B build_custom -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build_custom && ctest --test-dir build_custom --output-on-failure
```

CI does the same on every push. If this product ever needs a change in the
stack, the stack is missing an extension point.
