# Afterbar paints its JUCE controls in the standalone window. It has no Visage child HWND.
param([Parameter(Mandatory)][IntPtr]$WindowHandle)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$window = [System.Windows.Automation.AutomationElement]::FromHandle($WindowHandle)

function Get-VisibleControl([string]$name) {
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::NameProperty, $name)
    $control = $window.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $condition)
    if (!$control -or $control.Current.IsOffscreen -or $control.Current.BoundingRectangle.IsEmpty) {
        throw "Afterbar is missing the visible $name control"
    }
    return $control
}

$options = Get-VisibleControl 'Options'
$record = Get-VisibleControl 'Record MIDI'
$editor = [System.Windows.Automation.TreeWalker]::RawViewWalker.GetParent($record)
$bounds = $editor.Current.BoundingRectangle
$frame = $window.Current.BoundingRectangle
if ($editor.Current.IsOffscreen -or $bounds.Width -le $frame.Width / 2 -or $bounds.Height -le $frame.Height / 2) {
    throw "Afterbar's editor is missing or too small ($bounds in $frame)"
}
if ($bounds.Top -lt $options.Current.BoundingRectangle.Bottom) {
    throw "Afterbar overlaps the standalone controls ($bounds)"
}
"Afterbar editor below the standalone controls at $bounds"
