# Format an entire drive for a single partition using exFAT
# Overrides omarchy-fish, which carries on after a failed step and names
# mmcblk partitions wrongly.
function format-drive
    if test (count $argv) -ne 2
        echo "Usage: format-drive <device> <name>"
        echo "Example: format-drive /dev/sda 'My Stuff'"
        printf "\nAvailable drives:\n"
        lsblk -d -o NAME -n | awk '{print "/dev/"$1}'
        return 1
    end

    set -l device $argv[1]
    set -l label $argv[2]
    if not test -b $device
        echo "Error: $device is not a block device."
        return 1
    end

    echo "WARNING: This will completely erase all data on $device and label it '$label'."
    read -l -P "Are you sure you want to continue? (y/N): " confirm
    string match -qr '^[Yy]$' -- "$confirm"; or return

    sudo wipefs -a $device
    or begin; echo "Error: failed to wipe $device."; return 1; end
    sudo dd if=/dev/zero of=$device bs=1M count=100 status=progress
    or begin; echo "Error: failed to zero $device."; return 1; end
    sudo parted -s $device mklabel gpt mkpart primary 1MiB 100% set 1 msftdata on
    or begin; echo "Error: failed to partition $device."; return 1; end

    # Devices ending in a digit (nvme0n1, mmcblk0) put a p before the number
    set -l partition "$device"1
    string match -qr '[0-9]$' -- $device; and set partition "$device"p1

    sudo partprobe $device
    sudo udevadm settle

    if sudo mkfs.exfat -n $label $partition
        echo "Drive $device formatted as exFAT and labeled '$label'."
    else
        echo "Error: failed to format $partition as exFAT."
        return 1
    end
end
