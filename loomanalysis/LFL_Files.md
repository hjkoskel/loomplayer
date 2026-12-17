= Introduction =

A LFL file contains the information for a specific room (objects, scripts, sounds...).

00.LFL or 000.LFL are [[SCUMM/Technical_Reference/Index File|index files]] and their content is different than the other LFL files.

= SCUMM V0, V1 and V2 =

A LFL file is made of several resources, stored as chunks.

A chunk starts with its size stored as an UInt16LE followed by the data of the specified size. Then the next chunk starts with its size...

This continues until the end of file.

<table border="2" cellspacing="0" cellpadding="4">
<tr><th>Bytes</th><th>Data</th></tr>
<tr><td>2 bytes (UInt16LE)</td><td>Size of chunk 1</td></tr>
<tr><td>xx bytes</td><td>Data for chunk 1</td></tr>
<tr><td>2 bytes (UInt16LE)</td><td>Size of chunk 2</td></tr>
<tr><td>xx bytes</td><td>Data for chunk 2</td></tr>
<tr><td>...</td><td>...</td></tr>
</table>


The first chunk contains the [[SCUMM/Technical_Reference/Room resources|room resource]], following by one or more of:
* Room graphic resources
* [[SCUMM/Technical_Reference/Script resources|Script resources]]
* [[SCUMM/Technical_Reference/Sound resources|Sound resources]]
* [[SCUMM/Technical_Reference/Costume resources|Costume resources]]
* [[SCUMM/Technical_Reference/Charset resources|Charset resources]]
...
