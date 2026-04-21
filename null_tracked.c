// SPDX-License-Identifier: GPL-2.0

#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

/**
 * @file null_tracked.c
 * @brief A /dev/null replacement that tracks total bytes consumed.
 *
 * This module creates a character device /dev/null_tracked that behaves
 * like /dev/null but counts the total number of bytes written to it.
 * The count is exposed via:
 * - Device read
 * - Sysfs attribute
 * - Procfs entry
 */

MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("null_tracked");
MODULE_DESCRIPTION("/dev/null that counts every byte written to it");
MODULE_VERSION("1.0");

/**
 * @brief Global byte counter (atomic for SMP safety).
 */
static atomic64_t bytes_consumed = ATOMIC64_INIT(0);

/**
 * @brief Write handler for the device.
 *
 * Discards input data and increments the byte counter.
 *
 * @param filp File pointer
 * @param buf User buffer
 * @param count Number of bytes to write
 * @param ppos File position pointer
 * @return Number of bytes consumed
 */
static ssize_t null_write(struct file *filp, const char __user *buf,
			   size_t count, loff_t *ppos)
{
	atomic64_add((long long)count, &bytes_consumed);
	return (ssize_t)count;
}

/**
 * @brief Read handler for the device.
 *
 * Returns the current byte count as a string followed by newline.
 *
 * @param filp File pointer
 * @param buf User buffer
 * @param count Requested read size
 * @param ppos File position pointer
 * @return Number of bytes read
 */
static ssize_t null_read(struct file *filp, char __user *buf,
			  size_t count, loff_t *ppos)
{
	char tmp[32];
	int len;
	u64 total;

	total = (u64)atomic64_read(&bytes_consumed);
	len = snprintf(tmp, sizeof(tmp), "%llu\n", total);

	return simple_read_from_buffer(buf, count, ppos, tmp, len);
}

/**
 * @brief Seek handler for the device.
 *
 * Allows repositioning within a fixed-size buffer.
 *
 * @param filp File pointer
 * @param offset Offset value
 * @param whence Seek mode
 * @return New file position
 */
static loff_t null_llseek(struct file *filp, loff_t offset, int whence)
{
	return fixed_size_llseek(filp, offset, whence, 32);
}

/**
 * @brief Poll handler.
 *
 * Indicates the device is always writable.
 *
 * @param filp File pointer
 * @param wait Poll table
 * @return Poll mask
 */
static __poll_t null_poll(struct file *filp, poll_table *wait)
{
	return EPOLLOUT | EPOLLWRNORM;
}

/**
 * @brief File operations structure.
 */
static const struct file_operations null_fops = {
	.owner   = THIS_MODULE,
	.read    = null_read,
	.write   = null_write,
	.llseek  = null_llseek,
	.poll    = null_poll,
};

/**
 * @brief Misc device descriptor.
 */
static struct miscdevice null_tracked_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "null_tracked",
	.fops  = &null_fops,
	.mode  = 0666,
};

/**
 * @brief Sysfs show function.
 *
 * Returns the current byte count.
 *
 * @param dev Device pointer
 * @param attr Attribute pointer
 * @param buf Output buffer
 * @return Number of bytes written to buffer
 */
static ssize_t bytes_consumed_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%llu\n",
			  (unsigned long long)atomic64_read(&bytes_consumed));
}

/**
 * @brief Sysfs store function.
 *
 * Allows resetting the byte counter.
 *
 * @param dev Device pointer
 * @param attr Attribute pointer
 * @param buf Input buffer
 * @param count Buffer size
 * @return Number of bytes processed
 */
static ssize_t bytes_consumed_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	unsigned long long val;

	if (kstrtoull(buf, 10, &val))
		return -EINVAL;
	atomic64_set(&bytes_consumed, (long long)val);
	return count;
}

/**
 * @brief Sysfs attribute definition.
 */
static DEVICE_ATTR_RW(bytes_consumed);

/**
 * @brief Procfs show function.
 *
 * Outputs the byte counter value.
 *
 * @param m Seq file pointer
 * @param v Private data
 * @return 0 on success
 */
static int proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "bytes_consumed: %llu\n",
		   (unsigned long long)atomic64_read(&bytes_consumed));
	return 0;
}

/**
 * @brief Procfs open function.
 *
 * @param inode Inode pointer
 * @param file File pointer
 * @return Result of single_open
 */
static int proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, proc_show, NULL);
}

/**
 * @brief Procfs operations structure.
 */
static const struct proc_ops proc_fops = {
	.proc_open    = proc_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

/**
 * @brief Procfs entry pointer.
 */
static struct proc_dir_entry *proc_entry;

/**
 * @brief Module initialization function.
 *
 * Registers device, sysfs attribute, and procfs entry.
 *
 * @return 0 on success, error code otherwise
 */
static int __init null_tracked_init(void)
{
	int ret;

	ret = misc_register(&null_tracked_dev);
	if (ret) {
		pr_err("null_tracked: misc_register failed (%d)\n", ret);
		return ret;
	}

	ret = device_create_file(null_tracked_dev.this_device,
				 &dev_attr_bytes_consumed);
	if (ret) {
		pr_warn("null_tracked: could not create sysfs attribute (%d)\n",
			ret);
	}

	proc_entry = proc_create("null_tracked", 0444, NULL, &proc_fops);
	if (!proc_entry)
		pr_warn("null_tracked: could not create /proc/null_tracked\n");

	pr_info("null_tracked: registered as /dev/null_tracked (minor=%d)\n",
		null_tracked_dev.minor);
	pr_info("null_tracked: sysfs → /sys/class/misc/null_tracked/bytes_consumed\n");
	pr_info("null_tracked: procfs → /proc/null_tracked\n");
	return 0;
}

/**
 * @brief Module cleanup function.
 *
 * Removes procfs entry, sysfs attribute, and deregisters device.
 */
static void __exit null_tracked_exit(void)
{
	if (proc_entry)
		remove_proc_entry("null_tracked", NULL);

	device_remove_file(null_tracked_dev.this_device,
			   &dev_attr_bytes_consumed);

	misc_deregister(&null_tracked_dev);
	pr_info("null_tracked: unloaded. total bytes consumed: %llu\n",
		(unsigned long long)atomic64_read(&bytes_consumed));
}

module_init(null_tracked_init);
module_exit(null_tracked_exit);
