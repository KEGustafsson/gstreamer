# This file must be sourced using `source gstenv` or `. gstenv`.
# Do not run it directly.

gstenvexit () {{
    # reset old environment variables
{restore_vars}

    # Restore old PS1
    if ! [ -z "${{_OLD_GST_PS1+_}}" ] ; then
        PS1="$_OLD_GST_PS1"
        export PS1
        unset _OLD_GST_PS1
    fi

    unset GST_ENV_ACTIVE

    if [ ! "${{1-}}" = "nondestructive" ] ; then
        # Self destruct!
        unset -f gstenvexit
    fi
}}

# Unset irrelevant variables.
gstenvexit nondestructive

# Set environment variables
{export_vars}

# Set GST_ENV_ACTIVE
export GST_ENV_ACTIVE="{gst_version}"

# Update PS1 to show we are in GStreamer environment
if [ -z "${{GST_ENV_DISABLE_PROMPT-}}" ] ; then
    _OLD_GST_PS1="$PS1"
    PS1="[gst-{gst_version}] $PS1"
    export PS1
fi
