/**
 * @file pas_group.h
 * @brief Groups of runtime services: the registry through which the runtime binds only the groups a program needs.
 *
 * The services of the predefined routines of ISO 7185 that are not part of the core of the language are split by
 * functionality into groups (`enum pas_group` and the `PAS_GRP_<NAME>_SERVICES` lists of ffi_abi.h). Each group is
 * implemented in a source file of its own and described by a `pas_group_t`. The image of a program records the set of
 * groups that its code uses; `ffi_pascal_init()` binds exactly those groups: it routes their services to the code of
 * the group and runs the initialisation of the group. A service of a group that is not bound raises TRAP_GROUP.
 *
 * A group can also be left out of the runtime when it is built: each `PAS_WITH_<NAME>` switch below is 1 by default
 * and `-DPAS_WITH_<NAME>=0` removes the code and the data of that group (`make PAS_GROUPS="..."` in runtime/Makefile
 * does it). A runner built without a group refuses an image that needs it.
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef PAS_GROUP_H
#define PAS_GROUP_H

#include <stdint.h>
#include <stdio.h>

#include "ffi_abi.h"
#include "vm.h"

/** @name Build switches: 1 builds the group into the runtime, 0 leaves it out. */
/** @{ */
#ifndef PAS_WITH_MATH
#define PAS_WITH_MATH 1
#endif
#ifndef PAS_WITH_REAL
#define PAS_WITH_REAL 1
#endif
#ifndef PAS_WITH_ARITH
#define PAS_WITH_ARITH 1
#endif
#ifndef PAS_WITH_ORDINAL
#define PAS_WITH_ORDINAL 1
#endif
#ifndef PAS_WITH_HEAP
#define PAS_WITH_HEAP 1
#endif
#ifndef PAS_WITH_PACK
#define PAS_WITH_PACK 1
#endif
#ifndef PAS_WITH_FILE
#define PAS_WITH_FILE 1
#endif
#ifndef PAS_WITH_TEXT
#define PAS_WITH_TEXT 1
#endif
#ifndef PAS_WITH_REALIO
#define PAS_WITH_REALIO 1
#endif
/** @} */

#if PAS_WITH_TEXT && !PAS_WITH_FILE
#error "the text group uses the file group: build both or neither (PAS_WITH_TEXT, PAS_WITH_FILE)"
#endif
#if PAS_WITH_REALIO && !PAS_WITH_TEXT
#error "the realio group uses the text group: build both or neither (PAS_WITH_REALIO, PAS_WITH_TEXT)"
#endif

/**
 * @brief Entry point of a group: executes one of its services.
 * @param thread VM thread; the operands of the service are popped from its stack and the result is pushed onto it.
 * @param fn Service identifier (enum ffi_fn), one of the services of the group.
 * @param arg Service argument.
 */
typedef void (*pas_group_call_t)(vm_thread_t **thread, uint8_t fn, uint32_t arg);

/** @brief Description of one group of services. */
typedef struct {
    int id;                  /**< Identifier (enum pas_group). */
    const char *name;        /**< Lower-case name used in messages. */
    const uint8_t *services; /**< Identifiers of the services of the group (`PAS_GRP_<NAME>_SERVICES`). */
    uint32_t nservices;      /**< Number of entries of `services`. */
    pas_group_call_t call;   /**< Executes a service of the group. */
    void (*init)(FILE *in,
                 FILE *out); /**< Prepares the group for a run, or NULL. `in` and `out` are the standard files. */
    void (*shutdown)(void);  /**< Releases what the group holds, or NULL. */
} pas_group_t;

/** @brief Routes of the services of the bound groups, indexed by service identifier; NULL when the group is not bound.
 */
extern pas_group_call_t pas_group_route[256];

/**
 * @brief Adds the groups that the groups of a mask need.
 * @param mask Set of groups, bit `PAS_BIT(g)` for group `g`.
 * @return The mask together with every group it requires, directly or not.
 */
uint32_t pas_group_closure(uint32_t mask);

/** @brief Set of the groups that this runtime was built with. */
uint32_t pas_group_built(void);

/**
 * @brief Groups that a program needs and this runtime lacks.
 * @param mask Set of groups of the program.
 * @return The groups of the closure of `mask` that were not built, plus the bits that name no group; 0 when the
 *         runtime can run the program.
 */
uint32_t pas_group_missing(uint32_t mask);

/**
 * @brief Name of a group.
 * @param id Value of enum pas_group.
 * @return The name, or "?" when `id` names no group.
 */
const char *pas_group_name(int id);

/**
 * @brief Binds the groups of a program: routes their services and initialises them.
 * @param mask Set of groups of the program; the groups they require are bound too. Groups that were not built are
 *             skipped (see pas_group_missing()).
 * @param in Standard input of the program.
 * @param out Standard output of the program.
 */
void pas_group_bind(uint32_t mask, FILE *in, FILE *out);

/** @brief Shuts the bound groups down, in the reverse order of their binding, and removes their routes. */
void pas_group_unbind(void);

/** @name Groups, defined in the source file of each group (only when the group is built) */
/** @{ */
extern const pas_group_t pas_group_math;
extern const pas_group_t pas_group_real;
extern const pas_group_t pas_group_arith;
extern const pas_group_t pas_group_ordinal;
extern const pas_group_t pas_group_heap;
extern const pas_group_t pas_group_pack;
extern const pas_group_t pas_group_file;
extern const pas_group_t pas_group_text;
extern const pas_group_t pas_group_realio;
/** @} */

#endif /* PAS_GROUP_H */
