/*
 * IgnitionActivity.java - the system's NativeActivity, plus the import
 * of the game's files from a folder the player picks (the Storage Access
 * Framework, whose result only Java receives).
 *
 * src/platform/android.c calls startImport() when the app's folder has
 * no game, then polls importState() until the copy is done (1) or given
 * up (2). The game itself stays in libignition.so.
 */

package io.github.xesf.ignition;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.DialogInterface;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public class IgnitionActivity extends NativeActivity {
    private static final int PICK_FOLDER = 1;
    private static final int THEME = android.R.style.Theme_DeviceDefault_Dialog_Alert;

    /* 0 asking or copying, 1 copied, 2 given up. */
    private volatile int importState;
    private AlertDialog progress;

    /* One file to copy: where it is, and its path under the app's folder. */
    private static final class Entry {
        final String id;
        final String path;
        final long size;

        Entry(String id, String path, long size) {
            this.id = id;
            this.path = path;
            this.size = size;
        }
    }

    /* Called by the native thread. */
    public void startImport() {
        importState = 0;
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                ask(null);
            }
        });
    }

    public int importState() {
        return importState;
    }

    private void ask(String problem) {
        String text = "Ignition needs the game's files. Choose the folder that holds them: "
                + "the game as installed (the GOG or Steam release, or the CD's files), or "
                + "the disc image's .cue and .bin files. They are copied into the app's "
                + "folder.";
        if (problem != null) {
            text = problem + "\n\n" + text;
        }
        new AlertDialog.Builder(this, THEME)
                .setTitle("Import the game")
                .setMessage(text)
                .setCancelable(false)
                .setPositiveButton("Choose folder", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface d, int which) {
                        pick();
                    }
                })
                .setNegativeButton("Quit", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface d, int which) {
                        importState = 2;
                    }
                })
                .show();
    }

    private void pick() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);

        try {
            startActivityForResult(intent, PICK_FOLDER);
        } catch (ActivityNotFoundException e) {
            /* Some TVs have no file browser: the native side then says
             * how to copy the files by hand. */
            importState = 2;
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_FOLDER) {
            return;
        }
        if (result != RESULT_OK || data == null || data.getData() == null) {
            ask(null);
            return;
        }
        final Uri tree = data.getData();

        progress = new AlertDialog.Builder(this, THEME)
                .setTitle("Import the game")
                .setMessage("Looking at the folder...")
                .setCancelable(false)
                .show();
        new Thread(new Runnable() {
            @Override
            public void run() {
                copy(tree);
            }
        }, "ignition import").start();
    }

    /* The folder's children: document id, name, MIME type and size each. */
    private List<String[]> children(Uri tree, String parent) {
        List<String[]> out = new ArrayList<String[]>();
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parent);
        String[] columns = {
            Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
            Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE
        };
        Cursor c = getContentResolver().query(uri, columns, null, null, null);

        if (c == null) {
            return out;
        }
        try {
            while (c.moveToNext()) {
                out.add(new String[] {
                    c.getString(0), c.getString(1), c.getString(2),
                    c.isNull(3) ? "0" : c.getString(3)
                });
            }
        } finally {
            c.close();
        }
        return out;
    }

    private static boolean isDir(String[] child) {
        return Document.MIME_TYPE_DIR.equals(child[2]);
    }

    private static String lower(String s) {
        return s == null ? "" : s.toLowerCase(Locale.ROOT);
    }

    /* The game as installed has baltazar/; a disc image a .cue. */
    private boolean holdsGame(Uri tree, List<String[]> kids) {
        for (String[] k : kids) {
            String name = lower(k[1]);

            if (isDir(k) && name.equals("baltazar")) {
                return true;
            }
            if (!isDir(k) && name.endsWith(".cue")) {
                return true;
            }
            if (isDir(k) && name.equals("disc")) {
                for (String[] d : children(tree, k[0])) {
                    if (isDir(d) && lower(d[1]).equals("baltazar")) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    /* What the port does not read: with the files unpacked, the GOG
     * release's game.gog (the CD's data track, 390 MB), and the DOS and
     * Windows programs. */
    private static boolean skipped(String name, boolean dir, boolean unpacked) {
        String n = lower(name);

        if (dir) {
            return n.equals("dosbox");
        }
        return (unpacked && n.equals("game.gog")) || n.endsWith(".exe") || n.endsWith(".dll")
                || n.endsWith(".pdf");
    }

    private void walk(Uri tree, String parent, String path, boolean unpacked, List<Entry> out) {
        for (String[] k : children(tree, parent)) {
            boolean dir = isDir(k);

            if (k[1] == null || k[1].startsWith(".") || skipped(k[1], dir, unpacked)) {
                continue;
            }
            if (dir) {
                walk(tree, k[0], path + k[1] + "/", unpacked, out);
            } else {
                long size = 0;

                try {
                    size = Long.parseLong(k[3]);
                } catch (NumberFormatException e) {
                    size = 0;
                }
                out.add(new Entry(k[0], path + k[1], size));
            }
        }
    }

    private void say(final String text) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (progress != null) {
                    progress.setMessage(text);
                }
            }
        });
    }

    private void fail(final String problem) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (progress != null) {
                    progress.dismiss();
                    progress = null;
                }
                ask(problem);
            }
        });
    }

    private void copy(Uri tree) {
        String root = DocumentsContract.getTreeDocumentId(tree);
        List<String[]> top = children(tree, root);
        File dest = getExternalFilesDir(null);
        boolean unpacked = false;
        List<Entry> files = new ArrayList<Entry>();
        long total = 0, done = 0;
        byte[] buf = new byte[256 * 1024];
        ContentResolver cr = getContentResolver();
        int i;

        if (dest == null) {
            fail("The app's folder is not available.");
            return;
        }
        if (!holdsGame(tree, top)) {
            fail("That folder has neither the game's files nor a disc image (.cue).");
            return;
        }
        for (String[] k : top) {
            if (isDir(k) && lower(k[1]).equals("baltazar")) {
                unpacked = true;
            }
        }
        walk(tree, root, "", unpacked, files);
        for (Entry e : files) {
            total += e.size;
        }
        for (i = 0; i < files.size(); i++) {
            Entry e = files.get(i);
            File out = new File(dest, e.path);
            Uri doc = DocumentsContract.buildDocumentUriUsingTree(tree, e.id);
            InputStream in = null;
            OutputStream os = null;

            say(String.format(Locale.ROOT, "Copying the game's files: %d of %d (%d%%)",
                              i + 1, files.size(),
                              total > 0 ? (int)(done * 100 / total) : 0));
            try {
                File parent = out.getParentFile();

                if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                    throw new IOException("cannot make " + parent);
                }
                in = cr.openInputStream(doc);
                if (in == null) {
                    throw new IOException("cannot read " + e.path);
                }
                os = new FileOutputStream(out);
                for (int n; (n = in.read(buf)) > 0;) {
                    os.write(buf, 0, n);
                    done += n;
                }
            } catch (IOException ex) {
                fail("Copying " + e.path + " failed: " + ex.getMessage());
                return;
            } finally {
                try {
                    if (in != null) {
                        in.close();
                    }
                    if (os != null) {
                        os.close();
                    }
                } catch (IOException ex) {
                    /* Nothing more to do. */
                }
            }
        }
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (progress != null) {
                    progress.dismiss();
                    progress = null;
                }
                Toast.makeText(IgnitionActivity.this, "The game's files are in place.",
                               Toast.LENGTH_SHORT).show();
                importState = 1;
            }
        });
    }
}
