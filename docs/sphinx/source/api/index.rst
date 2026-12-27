API Reference
=============

.. toctree::
   :maxdepth: 2
   :caption: Modules

   type-system
   platform

Overview
--------

The dross library is organized into several modules, each providing specific functionality:

Type System
~~~~~~~~~~~

The core type system provides dynamic typing with value semantics:

- :doc:`type-system` - Dynamic types including value, boolean, number, string, timestamp, timezone, array, dictionary, data, and error

Platform Utilities
~~~~~~~~~~~~~~~~~~

Cross-platform utilities for system interaction:

- :doc:`platform` - Environment variables, file descriptors, filesystem paths, and XDG Base Directory support

Naming Conventions
------------------

The dross library follows consistent naming conventions:

- **Namespaces**: All lowercase (``dross``)
- **Classes**: All lowercase (``value``, ``string``, ``array``)
- **Functions**: Snake case (``to_string()``, ``get_value()``)
- **Constants**: CamelCase with 'k' prefix (``kDefaultValue``)
- **Concepts**: Snake case with ``_type`` suffix (``number_type``)

Error Handling
--------------

Operations that may fail report it through the return type rather than by
throwing:

- ``std::optional<T>`` for operations that may not produce a value
- ``std::expected<T, error>`` for operations that may fail with error information

Some operations are exceptions to that rule:

- The bounds-checked accessors — the const ``dictionary::operator[]``,
  ``array::operator[]`` and ``array::value_at()`` — throw
  ``std::out_of_range`` when the key or index is not present. Ask
  ``dictionary::contains()`` or ``array::length()`` before indexing.
- ``path``'s ``exists()`` calls the throwing form of
  ``std::filesystem::exists``, so an error while querying the path — as
  opposed to the path simply being absent — escapes as a
  ``std::filesystem::filesystem_error``.
- The default ``path`` constructor resolves ``"."`` with the throwing form of
  ``std::filesystem::absolute``.
- ``timestamp``'s ``+`` and ``-`` with a duration throw ``std::out_of_range``
  for a result outside the years 0 to 9999, which parsing accepts.
  ``timestamp::add()`` and ``timestamp::subtract()`` report it as
  ``std::nullopt`` instead.

Example:

.. code-block:: cpp

    void process_path(const std::string& path);
    void handle_error(const std::filesystem::filesystem_error& error);

    // Using std::optional
    auto env_value = dross::environment::value("MY_VAR");
    if (env_value) {
        std::cout << "Value: " << *env_value << std::endl;
    }

    // Using std::expected
    auto result = dross::path::mkdir(std::string{"/path/to/dir"});
    if (result) {
        process_path(result->string());
    } else {
        handle_error(result.error());
    }

Misuse
------

A call that breaks what the documentation requires of its caller, such as
``observable::get()`` from a thread that does not own the observable, is a
misuse rather than a failure, and stops the program. The library writes one
line to standard error naming the rule that was broken, then calls
``std::terminate()``.

A handler set with ``std::set_terminate()`` runs before the program ends, on
the thread the misuse was found on. When the misuse is a function that let an
exception out, ``std::current_exception()`` gives that exception there. The
library may be in the middle of its work, so the handler is not to call dross.

Memory Management
-----------------

The value types provide value semantics, apart from ``environment``, which
exposes only static members:

- Types are copyable and movable
- No manual memory management required
- RAII principles throughout
- Smart pointers used internally for implementation

Thread Safety
-------------

Unless otherwise documented:

- Types are not thread-safe for modification
- Const operations are thread-safe
- Copy construction and assignment create independent instances
