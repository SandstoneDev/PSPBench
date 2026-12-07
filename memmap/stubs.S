/*
 * The whole SysMemUserForUser import of this EBOOT.
 *
 * pspsdk's libpspuser stubs SysMemUserForUser but not sceKernelTotalMemSize (NID 0xACBD88CA,
 * the size of user partition 2; uOFW src/kd/sysmem/exports.exp and partition.c). Adding only
 * that one here would split the library's stubs ("psp-fixup-imports: stubs out of order", as in
 * MEMBENCH's kstubs.S), so this file owns the library header and every SysMemUserForUser function
 * of libpspuser; those libpspuser members are then never pulled. If a later change needs another
 * SysMemUserForUser function, the link fails with a duplicate __stub_module_SysMemUserForUser:
 * add the function here.
 *
 * NIDs: the first nine copied from pspsdk src/user/SysMemUserForUser.S, the last from uOFW.
 */
	.set noreorder

#include "pspimport.s"

	IMPORT_START	"SysMemUserForUser",0x40080000
	IMPORT_FUNC	"SysMemUserForUser",0xA291F107,sceKernelMaxFreeMemSize
	IMPORT_FUNC	"SysMemUserForUser",0xF919F628,sceKernelTotalFreeMemSize
	IMPORT_FUNC	"SysMemUserForUser",0x237DBD4F,sceKernelAllocPartitionMemory
	IMPORT_FUNC	"SysMemUserForUser",0xB6D61D02,sceKernelFreePartitionMemory
	IMPORT_FUNC	"SysMemUserForUser",0x9D9A5BA1,sceKernelGetBlockHeadAddr
	IMPORT_FUNC	"SysMemUserForUser",0x3FC9AE6A,sceKernelDevkitVersion
	IMPORT_FUNC	"SysMemUserForUser",0x13A5ABEF,sceKernelPrintf
	IMPORT_FUNC	"SysMemUserForUser",0x7591C7DB,sceKernelSetCompiledSdkVersion
	IMPORT_FUNC	"SysMemUserForUser",0xFC114573,sceKernelGetCompiledSdkVersion
	IMPORT_FUNC	"SysMemUserForUser",0xACBD88CA,sceKernelTotalMemSize
