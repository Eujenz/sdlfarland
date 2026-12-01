"""Kill running v2hunt.py / v2run.py python processes started from this worktree (never the DOSBox)."""
import subprocess
import sys

out = subprocess.run(['powershell', '-NoProfile', '-Command',
                      "Get-CimInstance Win32_Process | Where-Object {$_.CommandLine -match '(v2hunt.py|v2run.py).*out/v2/' -and "
                      "$_.Name -match 'python' -and $_.ProcessId -ne %d} | Select -ExpandProperty ProcessId" % __import__('os').getpid()],
                     capture_output=True, text=True).stdout.split()
for p in out:
    subprocess.run(['taskkill', '/PID', p, '/F'], capture_output=True)
print('killed', out)
