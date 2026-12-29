// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.webkit.MimeTypeMap;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** The chosen sync folder (a tree from Android's folder picker, ACTION_OPEN_DOCUMENT_TREE) as a SaveSync.Tree. Every
 *  provider failure, a revoked permission included, becomes an IOException, so SaveSync leaves things as they are.
 *  Nothing here deletes, moves or renames a document, except removeBackup: one of this app's own stamped folders in
 *  wwhd-sync-backups (the oldest beyond the last 10). */
final class SyncFolderTree implements SaveSync.Tree {
    private static final String[] COLUMNS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
        Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED};

    private static final class Row {
        final String id, name;
        final boolean directory;
        final long size, modified;
        Row(String id, String name, boolean directory, long size, long modified) {
            this.id = id; this.name = name; this.directory = directory; this.size = size; this.modified = modified;
        }
    }

    private final ContentResolver resolver;
    private final Uri tree;
    private final String rootId;
    private final Map<String, List<Row>> children = new HashMap<>();  // by document id, for one run

    SyncFolderTree(Context context, Uri tree) throws IOException {
        this.resolver = context.getContentResolver();
        this.tree = tree;
        try { rootId = DocumentsContract.getTreeDocumentId(tree); }
        catch (RuntimeException failure) { throw new IOException("Not a folder: " + tree, failure); }
    }

    /** The folder itself is there and is a folder (a folder deleted in a file manager still has its permission). */
    void checkRoot() throws IOException {
        try (Cursor c = resolver.query(DocumentsContract.buildDocumentUriUsingTree(tree, rootId),
                new String[] {Document.COLUMN_MIME_TYPE}, null, null, null)) {
            if (c == null || !c.moveToFirst() || !Document.MIME_TYPE_DIR.equals(c.getString(0)))
                throw new IOException("The sync folder is gone");
        } catch (RuntimeException failure) { throw new IOException("The sync folder cannot be read: " + failure.getMessage(), failure); }
    }

    private List<Row> rows(String id) throws IOException {
        List<Row> cached = children.get(id);
        if (cached != null) return cached;
        List<Row> out = new ArrayList<>();
        try (Cursor c = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), COLUMNS, null, null, null)) {
            if (c == null) throw new IOException("The sync folder cannot be read");
            while (c.moveToNext()) {
                String name = c.getString(1);
                if (name == null || name.isEmpty() || name.contains("/")) continue;
                out.add(new Row(c.getString(0), name, Document.MIME_TYPE_DIR.equals(c.getString(2)),
                    c.isNull(3) ? 0 : c.getLong(3), c.isNull(4) ? 0 : c.getLong(4)));
            }
        } catch (RuntimeException failure) { throw new IOException("The sync folder cannot be read: " + failure.getMessage(), failure); }
        children.put(id, out);
        return out;
    }

    private Row child(String parentId, String name) throws IOException {
        for (Row r : rows(parentId)) if (r.name.equals(name)) return r;
        return null;
    }

    /** A path's document (null when missing); "" is the folder itself. */
    private Row find(String path) throws IOException {
        if (path.isEmpty()) return new Row(rootId, "", true, 0, 0);
        String id = rootId;
        Row r = null;
        for (String part : path.split("/")) {
            r = child(id, part);
            if (r == null) return null;
            id = r.id;
        }
        return r;
    }

    @Override public List<SaveSync.Item> list(String dir) throws IOException {
        if (dir.isEmpty()) checkRoot();
        Row d = find(dir);
        List<SaveSync.Item> out = new ArrayList<>();
        if (d == null || !d.directory) return out;
        for (Row r : rows(d.id)) out.add(new SaveSync.Item(r.name, r.directory, r.size, r.modified));
        return out;
    }

    @Override public byte[] read(String path) throws IOException {
        Row r = find(path);
        if (r == null || r.directory) return null;
        try (InputStream in = resolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, r.id))) {
            if (in == null) throw new IOException("Cannot read " + path);
            return SaveSync.readAll(in);
        } catch (RuntimeException failure) { throw new IOException("Cannot read " + path + ": " + failure.getMessage(), failure); }
    }

    @Override public void write(String path, byte[] data) throws IOException {
        String[] parts = path.split("/");
        String parent = rootId;
        try {
            for (int i = 0; i < parts.length - 1; i++) {
                Row dir = child(parent, parts[i]);
                if (dir == null) dir = create(parent, Document.MIME_TYPE_DIR, parts[i]);
                else if (!dir.directory) throw new IOException("Not a folder: " + parts[i]);
                parent = dir.id;
            }
            String name = parts[parts.length - 1];
            Row file = child(parent, name);
            if (file == null) file = create(parent, mime(name), name);
            else if (file.directory) throw new IOException("A folder is in the way: " + path);
            // "wt": truncated and written in place (SaveSync keeps a record of a write until it reads back right)
            try (OutputStream out = resolver.openOutputStream(DocumentsContract.buildDocumentUriUsingTree(tree, file.id), "wt")) {
                if (out == null) throw new IOException("Cannot write " + path);
                out.write(data);
            }
        } catch (RuntimeException failure) {
            throw new IOException("Cannot write " + path + ": " + failure.getMessage(), failure);
        } finally {
            children.remove(parent);  // its size and time changed
        }
    }

    /** SaveSync.BackupRemover: wwhd-sync-backups/<stamp> only, and only a folder named like a stamp. */
    void removeBackup(String stamp) throws IOException {
        if (!SaveSync.isStamp(stamp)) throw new IOException("Not a backup folder: " + stamp);
        Row backups = find(SaveSync.FOLDER_BACKUPS);
        Row r = backups == null || !backups.directory ? null : child(backups.id, stamp);
        if (r == null || !r.directory) return;
        try {
            if (!DocumentsContract.deleteDocument(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, r.id)))
                throw new IOException("Cannot remove the old backup " + stamp);
        } catch (RuntimeException | java.io.FileNotFoundException failure) {
            throw new IOException("Cannot remove the old backup " + stamp + ": " + failure.getMessage(), failure);
        } finally { children.remove(backups.id); }
    }

    private Row create(String parentId, String mime, String name) throws IOException {
        Uri made;
        try {
            made = DocumentsContract.createDocument(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, parentId), mime, name);
        } catch (Exception failure) { throw new IOException("Cannot create " + name + ": " + failure.getMessage(), failure); }
        if (made == null) throw new IOException("Cannot create " + name + " (is the folder read-only?)");
        children.remove(parentId);
        Row r = child(parentId, name);
        // a provider that changed the name (an extension added, " (1)") made something else: refuse to use it
        if (r == null || !r.id.equals(DocumentsContract.getDocumentId(made)))
            throw new IOException("The folder stored " + name + " under another name");
        return r;
    }

    private static String mime(String name) {
        int dot = name.lastIndexOf('.');
        String type = dot < 0 ? null : MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT));
        return type != null ? type : "application/octet-stream";
    }
}
