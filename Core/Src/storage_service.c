#include "storage_service.h"

int storage_service_init(const storage_io *io)
{
    if (!io || !io->read || !io->program || !io->erase)
        return STORE_PARAM;

    /* TODO: Mount the catalog via storage_mount(). Copy the callbacks if
     * they are needed after init returns. Advertise the storage backend only
     * after it can answer STATUS and report the actual recovery outcome. */
    return STORE_STATE;
}

void storage_service_step(void)
{
    /* TODO: Drain a bounded batch from records_to_data, service a current
     * USB request/reply, and advance one pending maintenance step. */
}
