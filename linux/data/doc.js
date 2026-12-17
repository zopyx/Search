// Local document views: Markdown preview/edit toggle, Ctrl+S save,
// remote Markdown reload, archive extraction. Talks to main.c through the
// "searchdoc" script message handler; every page gets this script.
(function () {
  if (window.__searchDocReady) return;
  window.__searchDocReady = true;

  var preview = document.getElementById('preview');
  var editor = document.getElementById('editor');
  var toggle = document.getElementById('edit-toggle');
  var reload = document.getElementById('reload-btn');
  var extract = document.getElementById('extract-btn');
  var statusEl = document.getElementById('doc-status');
  var editing = false;

  function post(message) {
    if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchdoc) {
      window.webkit.messageHandlers.searchdoc.postMessage(message);
    }
  }

  window.__searchDocStatus = function (text, isError) {
    if (!statusEl) return;
    statusEl.textContent = text || '';
    statusEl.className = 'doc-status' + (isError ? ' error' : '');
  };

  window.__searchDocSetHtml = function (html) {
    if (preview) preview.innerHTML = html || '';
  };

  function syncMode() {
    if (!toggle || !editor || !preview) return;
    if (editing) {
      editor.style.display = 'block';
      preview.style.display = 'none';
      toggle.textContent = 'Preview';
      editor.focus();
    } else {
      editor.style.display = 'none';
      preview.style.display = 'block';
      toggle.textContent = 'Edit';
    }
  }

  if (toggle && editor) {
    toggle.addEventListener('click', function () {
      if (!editing) {
        editing = true;
        syncMode();
        window.__searchDocStatus('Editing — Ctrl+S saves');
      } else {
        editing = false;
        syncMode();
        post({ action: 'preview', content: editor.value });
      }
    });
  }

  window.__searchDocSave = function () {
    if (!editor) return;
    post({ action: 'save', content: editor.value });
  };

  document.addEventListener('keydown', function (e) {
    if ((e.ctrlKey || e.metaKey) && !e.altKey && (e.key === 's' || e.key === 'S')) {
      e.preventDefault();
      window.__searchDocSave();
    }
  });

  if (reload) {
    reload.addEventListener('click', function () {
      post({ action: 'reload' });
    });
  }

  if (extract) {
    extract.addEventListener('click', function () {
      extract.disabled = true;
      window.__searchDocStatus('Extracting…');
      post({ action: 'extract' });
    });
  }
})();
