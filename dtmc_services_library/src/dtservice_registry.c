#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>

#include <dtmc_services/dtservice_registry.h>

// --------------------------------------------------------------------------------------
static dterr_t*
dtservice_registry__allocate_entries(int32_t capacity, dtservice_registry_entry_t** entries)
{
    dterr_t* dterr = NULL;
    int32_t bytes = 0;

    DTERR_ASSERT_NOT_NULL(entries);
    *entries = NULL;

    if (capacity <= 0)
    {
        return dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "capacity must be > 0");
    }

    bytes = (int32_t)(sizeof(dtservice_registry_entry_t) * (size_t)capacity);

    DTERR_C(dtheaper_alloc_and_zero(bytes, "dtservice_registry_entries", (void**)entries));

cleanup:

    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_registry_create(dtservice_registry_t** self_ptr)
{
    dterr_t* dterr = NULL;
    dtservice_registry_t* self = NULL;

    DTERR_ASSERT_NOT_NULL(self_ptr);
    *self_ptr = NULL;

    DTERR_C(dtheaper_alloc((int32_t)sizeof(dtservice_registry_t), "dtservice_registry_t", (void**)&self));
    memset(self, 0, sizeof(dtservice_registry_t));

    DTERR_C(dtservice_registry__allocate_entries(DTSERVICE_REGISTRY_INITIAL_CAPACITY, &self->entries));

    self->count = 0;
    self->capacity = DTSERVICE_REGISTRY_INITIAL_CAPACITY;

    *self_ptr = self;
    self = NULL;

cleanup:
    if (self != NULL)
    {
        dtservice_registry_dispose(self);
    }

    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_registry_add( //
  dtservice_registry_t* self,
  dtservice_handle handle,
  dtservice_registry_config_t* config)
{
    dterr_t* dterr = NULL;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(handle);
    DTERR_ASSERT_NOT_NULL(config);

    if (self->count >= self->capacity)
    {
        dtservice_registry_entry_t* new_entries = NULL;
        int32_t new_capacity = 0;
        int32_t copy_byte_count = 0;

        new_capacity = self->capacity + DTSERVICE_REGISTRY_GROWTH;
        copy_byte_count = (int32_t)(sizeof(dtservice_registry_entry_t) * (size_t)self->count);

        DTERR_C(dtservice_registry__allocate_entries(new_capacity, &new_entries));
        memcpy(new_entries, self->entries, (size_t)copy_byte_count);

        dtheaper_free(self->entries);
        self->entries = new_entries;
        self->capacity = new_capacity;
    }

    self->entries[self->count].handle = handle;
    self->entries[self->count].config = *config;
    self->count += 1;

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_registry_get( //
  dtservice_registry_t* self,
  int32_t index,
  dtservice_handle* handle,
  dtservice_registry_config_t* config)
{
    dterr_t* dterr = NULL;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(handle);
    DTERR_ASSERT_NOT_NULL(config);

    *handle = NULL;

    if (index < 0)
    {
        goto cleanup;
    }

    if (index >= self->count)
    {
        goto cleanup;
    }

    *handle = self->entries[index].handle;
    *config = self->entries[index].config;

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
void
dtservice_registry_dispose(dtservice_registry_t* self)
{
    if (self == NULL)
    {
        return;
    }

    dtheaper_free(self->entries);

    dtheaper_free(self);
}
