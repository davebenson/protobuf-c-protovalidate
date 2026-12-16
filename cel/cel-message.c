/* CEL: the fields of messages (a stub until the reflection is written). */
#include "cel-internal.h"

Value
cel_message_select(CelCtx *c, const ProtobufCMessage *m, const char *field, int test_only)
{
	(void) m; (void) field; (void) test_only;
	return cel_error(c, "messages are not supported yet");
}
