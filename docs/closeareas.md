# Selective area closing

`LETO_CLOSEAREAS( { "ALIAS1", "ALIAS2" } )` explicitly closes up to 128
LETO work areas belonging to the calling thread and the same connection.
Other areas on that connection remain open. The server validates the complete
list before closing any area. One request closes the list after a capability
probe, which is cached per connection.

The call returns .T. on success. It returns .F. without closing the selected
areas if an alias is missing or duplicated, areas use different connections,
a transaction is active, an area has pending changes, any work area in the
calling thread has a relation, or the server does not support the feature.
Finish transactions and handle pending changes using the usual RDD operations
before calling it. The function does not commit or roll back data.

A failed or unexpected response after the close request makes the outcome
uncertain. The client closes the connection in that case. Do not retry the
individual closes on that connection. Reconnect and reopen required areas
according to the application's recovery procedure.

The batch reserves its connection while validating, sending and releasing the
areas. Independent connections can continue indexed RDD reads and updates. Connections
with the same numeric ID in separate thread-local pools remain independent.
The area registry uses a short separate lock. An ambiguous response requires
exclusive connection teardown, which can briefly delay other operations.
Normal SQL operations on an already selected connection can open and close
areas and run transactions while another connection closes a batch. Opening an
unknown endpoint, retrying on another connection, compiling complex index
expressions, and invoking application callbacks can still require the exclusive
gate. SQL integration of batch closing requires an explicit change at the point
where SQL owns and releases its temporary areas. Do not pass areas still in use by SQL or
application code.

The disposable Linux TLS test is `tests/run_closeareas.py`. It accepts paths
to a built server and a client compiled from `tests/test_closeareas.prg`.
Use `--old-server PATH` for the unsupported-server case and `--shared` for
a client built with `LETO_SHARED_POOL`. In shared mode the main thread owns
the connection and disconnects after the workers finish.

The TLS overlap test is `tests/run_closeareas_parallel.py`. Pass a server
executable and a client built from `tests/test_closeareas_parallel.prg`.
It delays one connection and checks a SQL JOIN, transactional UPDATE, and
indexed RDD seek and update on another before the batch close returns.
