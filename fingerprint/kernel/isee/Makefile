# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# TB375FC out-of-tree port (kernel 7.2.12): isee-ffa.ko only.
# Derived from the vendor 510 Makefile "isee-ffa-y" list. The non-ffa
# isee.ko target, tests/ and ut_tester/ are not built.

# ---- Kconfig-derived defines the sources test with #if IS_ENABLED() ----
# Only the symbols that are referenced by the built sources and that the
# TB375FC build enables:
#   CONFIG_MICROTRUST_FP_DRIVER  (tz_driver/teei_client_main.c)
#   CONFIG_MICROTRUST_TZ_LOG     (tz_driver/tz_log.c, Kconfig default y)
# Left UNDEFINED on purpose (Kconfig default n, or MTK-only):
#   CONFIG_MICROTRUST_DYNAMIC_CORE, CONFIG_MICROTRUST_DEBUG,
#   CONFIG_MICROTRUST_TEST_DRIVERS, CONFIG_MICROTRUST_UNITTEST_SUPPORT,
#   CONFIG_MICROTRUST_TZ_DRIVER_MTK_BOOTPROF, CONFIG_MICROTRUST_TZ_DRIVER_MTK_TRACING,
#   CONFIG_MICROTRUST_TZDRIVER_DYNAMICAL_DEBUG, CONFIG_MTPROF, CONFIG_MTK_ENG_BUILD
ccflags-y += -DCONFIG_MICROTRUST_FP_DRIVER=1
ccflags-y += -DCONFIG_MICROTRUST_TZ_LOG=1

# Vendor per-directory flags (tz_driver, tz_vfs, teei_fp, tz_dcih, ut_keymaster)
ccflags-y += -DDEBUG_DO -DUT_DMA_ZONE -fno-pic -Wno-error

# FF-A bus is our own out-of-tree module (ffa-probe). The kernel has
# CONFIG_ARM_FFA_TRANSPORT unset, so make <linux/arm_ffa.h> expose the
# real ffa_driver_register() prototypes (module case).
ccflags-y += -DCONFIG_ARM_FFA_TRANSPORT_MODULE=1

# ---- include paths (vendor: common/include, tz_dcih, public, tz_driver/include) ----
ccflags-y += -I$(src)/common/include
ccflags-y += -I$(src)/public
ccflags-y += -I$(src)/tz_dcih
ccflags-y += -I$(src)/tz_driver -I$(src)/tz_driver/include
ccflags-y += -I$(src)/tee -I$(src)/tee/soter
ccflags-y += -I$(src)/tz_vfs -I$(src)/teei_fp
ccflags-y += -I$(src)/ut_keymaster

obj-m += isee-ffa.o
isee-ffa-y := tee/tee_core.o \
              tee/capi_proxy.o \
              tee/tee_client_api.o \
              tee/tee_shm.o \
              tee/tee_shm_pool.o \
              tee/soter/core.o \
              tee/soter/call.o \
              tee/soter/soter_ffa_abi.o \
              ut_keymaster/ut_keymaster.o \
              tz_driver/teei_fp.o \
              tz_driver/teei_client_transfer_data.o \
              tz_driver/teei_smc_call.o \
              tz_driver/sysfs.o \
              tz_driver/teei_cancel_cmd.o \
              tz_driver/fdrv.o \
              tz_driver/notify_queue.o \
              tz_driver/switch_queue.o \
              tz_driver/teei_keymaster.o \
              tz_driver/teei_task_link.o \
              tz_driver/tz_log.o \
              tz_driver/irq_register.o \
              tz_driver/teei_client_main.o \
              tz_driver/backward_driver.o \
              tz_vfs/fp_vendor.o \
              tz_vfs/vfsFun.o \
              tz_dcih/tz_dcih_test.o \
              tz_dcih/tz_dcih.o \
              teei_fp/fp_func.o

